//===--- SemaSafeCTags.cpp - Safe C tagged unions: which member is live ---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A dataflow over each function's CFG: which value each tag field holds, so a
// member of a tagged union is read or written only where its tag names it.
// Split from SemaSafeC.cpp, whose helpers it shares through SafeCState.h.
//
//===----------------------------------------------------------------------===//

#include "SafeCState.h"
#include "clang/AST/Attr.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Analysis/Analyses/MemberAccessPath.h"
#include "clang/Analysis/CFG.h"
#include "clang/AST/SafeCTypes.h"
#include "clang/Basic/Builtins.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "clang/Basic/DiagnosticSema.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Lex/HeaderSearch.h"
#include "clang/Lex/HeaderSearchOptions.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Sema/Sema.h"
#include "llvm/Support/Path.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/Support/CommandLine.h"
#include <functional>

using namespace clang;
using namespace clang::safec;

namespace {
/// A tag place: the shared member path type (also used by the nullability
/// analysis), so tag and null facts are keyed the same way.
using TagPath = MemberAccessPath;

/// The path of a struct expression: a variable itself (no fields), or a
/// member chain (`p->a`, `(*p).a`, `v.b.c`).
static std::optional<TagPath> structPath(const Expr *E) {
  if (const auto *DRE =
          dyn_cast<DeclRefExpr>(ignoreBoundsSafetyWrappers(E)))
    if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl()))
      return TagPath{VD, {}};
  if (const auto *UO =
          dyn_cast<UnaryOperator>(ignoreBoundsSafetyWrappers(E));
      UO && UO->getOpcode() == UO_Deref)
    return structPath(UO->getSubExpr());
  return decomposeMemberAccess(E);
}

/// The values a tag may hold on every path here (a case list can give
/// several, as `case RECT: case SQUARE:` does).
/// Written is false after a tag write until the member it names is written:
/// until then the union still holds the old member's bytes.
struct TagValues : llvm::SmallVector<llvm::APSInt, 2> {
  using llvm::SmallVector<llvm::APSInt, 2>::SmallVector;
  bool Written = true;
};
using TagFacts = llvm::SmallVector<std::pair<TagPath, TagValues>, 4>;

static const TagValues *lookupFact(const TagFacts &F, const TagPath &P) {
  for (const auto &[K, V] : F)
    if (K == P)
      return &V;
  return nullptr;
}
static void setFact(TagFacts &F, const TagPath &P,
                    std::optional<llvm::APSInt> V, bool Written = true) {
  llvm::erase_if(F, [&](const auto &KV) { return KV.first == P; });
  if (V || !Written) {
    // No value: the tag is unknown, but an unwritten member stays known.
    TagValues Vs;
    if (V)
      Vs.push_back(*V);
    Vs.Written = Written;
    F.push_back({P, Vs});
  }
}
// A tag changed somewhere this analysis cannot see the member written: the
// tag is unknown and the member must be written before it is read.
static void unwriteIf(TagFacts &F,
                      llvm::function_ref<bool(const TagPath &)> Pred) {
  for (auto &KV : F)
    if (Pred(KV.first)) {
      KV.second.clear();
      KV.second.Written = false;
    }
}
static bool hasValue(const TagValues &Vs, const llvm::APSInt &V) {
  return llvm::any_of(Vs, [&](const llvm::APSInt &W) {
    return llvm::APSInt::isSameValue(W, V);
  });
}
// Forgetting a tag keeps one thing: that its member was not written since
// the tag last changed. An empty value set is "tag unknown"; a later test
// narrows it again but must not make the member look written (the union
// still holds the old member's bytes).
static void forgetFact(TagFacts &F, const TagPath &P) {
  for (auto I = F.begin(); I != F.end(); ++I)
    if (I->first == P) {
      if (I->second.Written)
        F.erase(I);
      else
        I->second.clear();
      return;
    }
}
static void killRoot(TagFacts &F, const ValueDecl *Root) {
  llvm::SmallVector<TagPath, 2> Paths;
  for (const auto &KV : F)
    if (KV.first.Root == Root)
      Paths.push_back(KV.first);
  for (const TagPath &P : Paths)
    forgetFact(F, P);
}
// A tag test narrows the values the tag may hold; whether the member was
// written since the tag changed stays as it was.
static void narrowFact(TagFacts &F, const TagPath &P, llvm::APSInt V) {
  const TagValues *Old = lookupFact(F, P);
  setFact(F, P, V, Old ? Old->Written : true);
}


/// For `x.tag == C` (either order, or !=): the tag path, constant, and
/// whether the comparison is ==.
static bool matchTagTest(const ASTContext &Ctx, const Expr *Cond, TagPath &P,
                         llvm::APSInt &V, bool &Eq) {
  Cond = Cond->IgnoreParenImpCasts();
  if (const auto *UO = dyn_cast<UnaryOperator>(Cond);
      UO && UO->getOpcode() == UO_LNot) {
    if (!matchTagTest(Ctx, UO->getSubExpr(), P, V, Eq))
      return false;
    Eq = !Eq;
    return true;
  }
  // A bare tag as a condition (`if (r.ok)`) tests it against true.
  if (const auto *ME = dyn_cast<MemberExpr>(Cond))
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
        F && isTagField(F) && F->getType()->isBooleanType())
      if (std::optional<TagPath> Path = structPath(ME)) {
        P = *Path;
        V = llvm::APSInt(llvm::APInt(Ctx.getIntWidth(F->getType()), 1),
                         /*isUnsigned=*/true);
        Eq = true;
        return true;
      }
  const auto *BO = dyn_cast<BinaryOperator>(Cond);
  if (!BO || !BO->isEqualityOp())
    return false;
  for (auto [A, B] : {std::pair(BO->getLHS(), BO->getRHS()),
                      std::pair(BO->getRHS(), BO->getLHS())}) {
    const auto *ME = dyn_cast<MemberExpr>(A->IgnoreParenImpCasts());
    const auto *F = ME ? dyn_cast<FieldDecl>(ME->getMemberDecl()) : nullptr;
    std::optional<llvm::APSInt> C = B->getIntegerConstantExpr(Ctx);
    if (!F || !C || !isTagField(F))
      continue;
    std::optional<TagPath> Path = structPath(A);
    if (!Path)
      continue;
    P = *Path;
    V = *C;
    Eq = BO->getOpcode() == BO_EQ;
    return true;
  }
  return false;
}

/// Whether a fact about \p Root can be changed through some other path: a
/// parameter or global, a pointer, or a local whose address was taken.
static bool mayBeAliased(const VarDecl *Root,
                         const llvm::DenseSet<const VarDecl *> &AddrTaken) {
  return !Root || isa<ParmVarDecl>(Root) || Root->hasGlobalStorage() ||
         Root->getType()->isPointerType() || AddrTaken.count(Root);
}

/// Updates facts for one statement (assignments to tags, kills).
static void transfer(const ASTContext &Ctx, const Stmt *St, TagFacts &F,
                     const llvm::DenseSet<const VarDecl *> &AddrTaken) {
  // `struct S s = {TAG, ...}`: an initializer sets each tag it names.
  if (const auto *DS = dyn_cast<DeclStmt>(St)) {
    for (const Decl *D : DS->decls())
      if (const auto *VD = dyn_cast<VarDecl>(D)) {
        killRoot(F, VD);
        const auto *ILE =
            VD->getInit()
                ? dyn_cast<InitListExpr>(VD->getInit()->IgnoreParenImpCasts())
                : nullptr;
        const RecordDecl *RD = VD->getType()->getAsRecordDecl();
        if (!ILE || !RD)
          continue;
        if (const InitListExpr *Sem = ILE->getSemanticForm())
          ILE = Sem;
        unsigned I = 0;
        for (const FieldDecl *Fld : RD->fields()) {
          if (Fld->isUnnamedBitField())
            continue;
          if (I >= ILE->getNumInits())
            break;
          const Expr *Init = ILE->getInit(I++);
          if (Init && isTagField(Fld))
            setFact(F, TagPath{VD, {Fld}}, Init->getIntegerConstantExpr(Ctx));
        }
      }
    return;
  }
  if (const auto *BO = dyn_cast<BinaryOperator>(St); BO && BO->isAssignmentOp()) {
    const Expr *L = BO->getLHS()->IgnoreParenImpCasts();
    if (const auto *ME = dyn_cast<MemberExpr>(L)) {
      if (const auto *Fld = dyn_cast<FieldDecl>(ME->getMemberDecl());
          Fld && isTagField(Fld)) {
        if (std::optional<TagPath> P = structPath(L)) {
          // The same tag of another struct may be this one under another
          // name (`q = &x; q->kind = ...`): forget those.
          unwriteIf(F, [&](const TagPath &Q) {
            return Q.Fields.back() == Fld && Q.Root != P->Root &&
                   mayBeAliased(Q.Root, AddrTaken);
          });
          // The union still holds the old member's bytes until the newly
          // named member is written.
          setFact(F, *P,
                  BO->getOpcode() == BO_Assign
                      ? BO->getRHS()->getIntegerConstantExpr(Ctx)
                      : std::nullopt,
                  /*Written=*/false);
          return;
        } else {
          // A tag written through a place the analysis cannot name (a[j].k):
          // it may be any struct's tag of this kind.
          unwriteIf(F, [&](const TagPath &Q) { return Q.Fields.back() == Fld; });
          return;
        }
      }
    }
    // Reassigning a variable, or a struct holding a tag, forgets its tags.
    if (std::optional<TagPath> P = structPath(L))
      if (P->Fields.empty() || L->getType()->isRecordType())
        killRoot(F, P->Root);
    return;
  }
  if (const auto *UO = dyn_cast<UnaryOperator>(St);
      UO && UO->isIncrementDecrementOp())
    if (std::optional<TagPath> P = structPath(UO->getSubExpr()))
      forgetFact(F, *P);
  // A call may change any tag it can reach: through a modifiable pointer
  // argument, or through globals (any function not known to touch none).
  if (const auto *Call = dyn_cast<CallExpr>(St)) {
    const FunctionDecl *Callee = Call->getDirectCallee();
    bool CallsBack = llvm::any_of(Call->arguments(), [](const Expr *A) {
      return A->getType()->isFunctionPointerType();
    });
    bool Library = Callee && (Call->getBuiltinCallee() ||
                              Ctx.getSourceManager().isInSystemHeader(
                                  Callee->getCanonicalDecl()->getLocation()));
    bool Pure = Callee && (Callee->hasAttr<PureAttr>() ||
                           Callee->hasAttr<ConstAttr>());
    bool Modifies = !(Pure || (Library && !CallsBack));
    for (const Expr *A : Call->arguments()) {
      QualType T = A->getType();
      if (!T->isPointerType() || T->getPointeeType().isConstQualified())
        continue;
      Modifies = true;
      if (const VarDecl *Root = safec::rootVar(A))
        killRoot(F, Root);
    }
    if (Modifies) {
      llvm::SmallVector<TagPath, 2> Paths;
      for (const auto &KV : F)
        if (mayBeAliased(KV.first.Root, AddrTaken))
          Paths.push_back(KV.first);
      for (const TagPath &P : Paths)
        forgetFact(F, P);
    }
  }
}

/// Facts on the edge from block B to successor index I (true = 0, false = 1
/// for an if; case labels for a switch).
static TagFacts edgeFacts(const ASTContext &Ctx, const CFGBlock &B,
                          unsigned I, const CFGBlock *Succ, TagFacts F) {
  const Stmt *Term = B.getTerminatorStmt();
  if (const Expr *Cond = B.getLastCondition(); Cond && !isa<SwitchStmt>(Term)) {
    TagPath P;
    llvm::APSInt V;
    bool Eq;
    if (matchTagTest(Ctx, Cond, P, V, Eq)) {
      if ((I == 0) == Eq)
        narrowFact(F, P, V);
      else if (P.Fields.back()->getType()->isBooleanType())
        // A bool that is not one value is the other.
        narrowFact(F, P, llvm::APSInt(llvm::APInt(V.getBitWidth(), V == 0),
                                      V.isUnsigned()));
    }
  }
  if (const auto *SS = dyn_cast_or_null<SwitchStmt>(Term); SS && Succ)
    if (const auto *CS = dyn_cast_or_null<CaseStmt>(Succ->getLabel()))
      if (const auto *ME =
              dyn_cast<MemberExpr>(SS->getCond()->IgnoreParenImpCasts()))
        if (const auto *Fld = dyn_cast<FieldDecl>(ME->getMemberDecl());
            Fld && isTagField(Fld) && !CS->getRHS())
          if (std::optional<TagPath> P = structPath(ME))
            if (std::optional<llvm::APSInt> V =
                    CS->getLHS()->getIntegerConstantExpr(Ctx))
              narrowFact(F, *P, *V);
  return F;
}

/// At a join: a tag stays known if both paths know it; it may then hold the
/// values either path allows.
static TagFacts meet(const TagFacts &A, const TagFacts &B) {
  TagFacts R;
  for (const auto &[K, V] : A)
    if (const TagValues *W = lookupFact(B, K)) {
      TagValues U;
      // Unknown on either path (an empty set) stays unknown.
      if (!V.empty() && !W->empty()) {
        U = V;
        for (const llvm::APSInt &X : *W)
          if (!hasValue(U, X))
            U.push_back(X);
      }
      U.Written = V.Written && W->Written;
      if (!U.empty() || !U.Written)
        R.push_back({K, U});
    } else if (!V.Written) {
      // Known on one path only: the tag is unknown, but an unwritten member
      // on that path must still be written before it is read.
      TagValues U;
      U.Written = false;
      R.push_back({K, U});
    }
  for (const auto &[K, W] : B)
    if (!lookupFact(A, K) && !W.Written) {
      TagValues U;
      U.Written = false;
      R.push_back({K, U});
    }
  return R;
}
static bool sameFacts(const TagFacts &A, const TagFacts &B) {
  if (A.size() != B.size())
    return false;
  for (const auto &[K, V] : A) {
    const TagValues *W = lookupFact(B, K);
    if (!W || W->size() != V.size() || W->Written != V.Written)
      return false;
  }
  return true;
}
} // namespace

/// `struct T x = {.tag = V, .m = ...}` must fill a member live for V.
static void checkTagInits(Sema &S, const DeclStmt *DS) {
  for (const Decl *D : DS->decls()) {
    const auto *VD = dyn_cast<VarDecl>(D);
    const Expr *VInit = VD && VD->getInit()
                            ? VD->getInit()->IgnoreParenImpCasts()
                            : nullptr;
    if (const auto *CLE = dyn_cast_or_null<CompoundLiteralExpr>(VInit))
      VInit = CLE->getInitializer()->IgnoreParenImpCasts();
    const auto *ILE = dyn_cast_or_null<InitListExpr>(VInit);
    const RecordDecl *RD = VD ? VD->getType()->getAsRecordDecl() : nullptr;
    if (!ILE || !RD)
      continue;
    if (const InitListExpr *Sem = ILE->getSemanticForm())
      ILE = Sem;
    std::optional<llvm::APSInt> TagV;
    const FieldDecl *TagF = nullptr;
    unsigned I = 0;
    llvm::SmallVector<std::pair<const FieldDecl *, const Expr *>, 4> Inits;
    for (const FieldDecl *F : RD->fields()) {
      if (F->isUnnamedBitField())
        continue;
      if (I >= ILE->getNumInits())
        break;
      Inits.push_back({F, ILE->getInit(I++)});
    }
    for (auto [F, Init] : Inits)
      if (Init && isTagField(F)) {
        TagF = F;
        TagV = Init->getIntegerConstantExpr(S.Context);
      }
    if (TagF && !TagV)
      // A tag known only at run time, with a member written beside it.
      for (auto [F, Init] : Inits)
        if (Init && taggedByName(F->getType()) == TagF->getName() &&
            isa<InitListExpr>(Init->IgnoreParenImpCasts()) &&
            !isa<ImplicitValueInitExpr>(Init))
          S.SafeCDiag(Init->getBeginLoc(), "tag-init-unknown") << TagF;
    if (!TagF || !TagV)
      continue;
    for (auto [F, Init] : Inits) {
      if (taggedByName(F->getType()) != TagF->getName() || !Init)
        continue;
      const auto *UILE = dyn_cast<InitListExpr>(Init->IgnoreParenImpCasts());
      if (!UILE)
        continue;
      if (const InitListExpr *Sem = UILE->getSemanticForm())
        UILE = Sem;
      const FieldDecl *Member = UILE->getInitializedFieldInUnion();
      if (!Member || UILE->getNumInits() == 0)
        continue;
      bool Live = false;
      whenValues(S.Context, F->getType()->getAsRecordDecl(),
                 [&](const FieldDecl *M, llvm::APSInt V, SourceLocation) {
                   if (M == Member && llvm::APSInt::isSameValue(V, *TagV))
                     Live = true;
                 });
      if (!Live)
        S.SafeCDiag(UILE->getBeginLoc(), "union-init-mismatch")
            << toString(*TagV, 10) << Member;
    }
  }
}

void clang::checkSafeCTaggedAccess(Sema &S, Decl *Fn, Stmt *Body) {
  if (!Fn || !Body)
    return;
  // Quick exit: no member of a tagged union is named in this body.
  struct Finder : RecursiveASTVisitor<Finder> {
    bool Any = false;
    Sema *S = nullptr;
    // `t.k = V;` is followed at once by a write of the member V selects:
    // until then whoever is given t trusts a tag that does not match.
    llvm::SmallPtrSet<const Expr *, 8> Paired;
    static const Expr *bare(const Stmt *St) {
      const auto *E = dyn_cast_or_null<Expr>(St);
      while (E) {
        E = E->IgnoreParenImpCasts();
        if (const auto *M = dyn_cast<MaterializeSequenceExpr>(E))
          E = M->getWrappedExpr();
        else if (const auto *B = dyn_cast<BoundsCheckExpr>(E))
          E = B->getGuardedExpr();
        else if (const auto *C = dyn_cast<ExprWithCleanups>(E))
          E = C->getSubExpr();
        else
          break;
      }
      return E;
    }
    static const MemberExpr *tagWrite(const Stmt *St, const BinaryOperator *&BO) {
      BO = dyn_cast_or_null<BinaryOperator>(bare(St));
      if (!BO || BO->getOpcode() != BO_Assign)
        return nullptr;
      const auto *ME = dyn_cast<MemberExpr>(BO->getLHS()->IgnoreParens());
      const auto *F = ME ? dyn_cast<FieldDecl>(ME->getMemberDecl()) : nullptr;
      return F && isTagField(F) ? ME : nullptr;
    }
    // The union tagged by F, when some member holds pointers.
    static const RecordDecl *unionOf(const FieldDecl *F) {
      for (const FieldDecl *U : F->getParent()->fields())
        if (taggedByName(U->getType()) == F->getName())
          return U->getType()->getAsRecordDecl();
      return nullptr;
    }
    bool matches(const MemberExpr *Tag, const BinaryOperator *BO,
                 const Stmt *Next) {
      const auto *TF = cast<FieldDecl>(Tag->getMemberDecl());
      const RecordDecl *U = unionOf(TF);
      if (!U)
        return true;
      bool Pointers = false;
      for (const FieldDecl *M : U->fields())
        Pointers |= !S->isSafeCPlainData(S->Context, M->getType(), true);
      if (!Pointers)
        return true;
      auto V = BO->getRHS()->getIntegerConstantExpr(S->Context);
      if (!V)
        return false;
      llvm::SmallPtrSet<const FieldDecl *, 4> Live;
      whenValues(S->Context, U,
                 [&](const FieldDecl *M, llvm::APSInt W, SourceLocation) {
                   if (llvm::APSInt::isSameValue(W, *V))
                     Live.insert(M);
                 });
      if (Live.empty())
        return true; // a value with no member: nothing can be read
      const auto *W = dyn_cast_or_null<BinaryOperator>(bare(Next));
      if (!W || W->getOpcode() != BO_Assign)
        return false;
      const auto *ME = dyn_cast<MemberExpr>(W->getLHS()->IgnoreParens());
      if (!ME || !Live.contains(dyn_cast<FieldDecl>(ME->getMemberDecl())))
        return false;
      // The same object: `b.k = ..; b.u.p = ..` or through an anonymous union.
      const Expr *Base = ME->getBase()->IgnoreParenImpCasts();
      if (const auto *UM = dyn_cast<MemberExpr>(Base);
          UM && UM->getType()->getAsRecordDecl() == U) {
        Base = UM->getBase()->IgnoreParenImpCasts();
      }
      std::string A, B;
      llvm::raw_string_ostream OA(A), OB(B);
      Base->printPretty(OA, nullptr, S->getPrintingPolicy());
      Tag->getBase()->IgnoreParenImpCasts()->printPretty(
          OB, nullptr, S->getPrintingPolicy());
      if (A != B || Base->HasSideEffects(S->Context))
        return false;
      // Nothing may look at the object between the two.
      struct Calls : RecursiveASTVisitor<Calls> {
        bool Any = false;
        bool VisitCallExpr(CallExpr *C) {
          for (const Expr *Arg : C->arguments())
            Any |= Arg->getType()->isAnyPointerType() ||
                   Arg->getType()->isRecordType();
          return true;
        }
      } Cs;
      Cs.TraverseStmt(const_cast<Expr *>(W->getRHS()));
      const VarDecl *Root = safec::rootVar(Base);
      if (!Cs.Any)
        return true;
      // (A local the call is not given a pointer to is out of its reach.)
      struct Names : RecursiveASTVisitor<Names> {
        const VarDecl *VD;
        bool Any = false;
        bool VisitDeclRefExpr(DeclRefExpr *D) {
          Any |= D->getDecl() == VD;
          return true;
        }
      } Ns;
      Ns.VD = Root;
      Ns.TraverseStmt(const_cast<Expr *>(W->getRHS()));
      return Root && Root->isLocalVarDecl() && Root->getType()->isRecordType() &&
             !Ns.Any;
    }
    bool VisitCompoundStmt(CompoundStmt *CS) {
      for (auto I = CS->body_begin(), E = CS->body_end(); I != E; ++I) {
        const BinaryOperator *BO;
        if (const MemberExpr *T = tagWrite(*I, BO))
          if (matches(T, BO, std::next(I) == E ? nullptr : *std::next(I)))
            Paired.insert(BO);
      }
      return true;
    }
    bool VisitBinaryOperator(BinaryOperator *BO) {
      const BinaryOperator *Same;
      const MemberExpr *T = tagWrite(BO, Same);
      if (T && Same == BO && !Paired.contains(BO) && !matches(T, BO, nullptr))
        S->SafeCDiag(BO->getOperatorLoc(), "tag-unpaired") << T->getMemberDecl();
      return true;
    }
    // Initializers are checked whether or not a member is named later.
    bool VisitDeclStmt(DeclStmt *DS) {
      checkTagInits(*S, DS);
      return true;
    }
    bool VisitMemberExpr(MemberExpr *ME) {
      if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl()))
        if (const RecordDecl *P = F->getParent(); P && P->isUnion() &&
            getSafeCAnnotation(P, "safec_tagged_by"))
          Any = true;
      return true;
    }
  } Find;
  Find.S = &S;
  Find.TraverseStmt(Body);
  if (!Find.Any)
    return;

  // Locals whose address escapes may change behind a name the analysis sees.
  struct AddrFinder : RecursiveASTVisitor<AddrFinder> {
    llvm::DenseSet<const VarDecl *> Taken;
    void note(const Expr *E) {
      while (true) {
        E = E->IgnoreParenImpCasts();
        if (const auto *ME = dyn_cast<MemberExpr>(E); ME && !ME->isArrow())
          E = ME->getBase();
        else if (const auto *ASE = dyn_cast<ArraySubscriptExpr>(E))
          E = ASE->getBase();
        else
          break;
      }
      if (const auto *DRE = dyn_cast<DeclRefExpr>(E))
        if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl()))
          Taken.insert(VD);
    }
    bool VisitUnaryOperator(UnaryOperator *UO) {
      if (UO->getOpcode() == UO_AddrOf)
        note(UO->getSubExpr());
      return true;
    }
    bool VisitImplicitCastExpr(ImplicitCastExpr *ICE) {
      if (ICE->getCastKind() == CK_ArrayToPointerDecay)
        note(ICE->getSubExpr());
      return true;
    }
  } Addr;
  Addr.TraverseStmt(Body);

  // Members written (`x.m = v`): a write needs the tag set, and makes the
  // member written; a read needs both.
  struct LHSFinder : RecursiveASTVisitor<LHSFinder> {
    llvm::DenseSet<const MemberExpr *> Writes;
    bool VisitBinaryOperator(BinaryOperator *BO) {
      if (BO->getOpcode() == BO_Assign)
        if (const auto *ME = dyn_cast<MemberExpr>(BO->getLHS()->IgnoreParens()))
          Writes.insert(ME);
      return true;
    }
  } LHS;
  LHS.TraverseStmt(Body);

  CFG::BuildOptions Opts;
  Opts.setAllAlwaysAdd(); // every member access is its own element
  std::unique_ptr<CFG> G = CFG::buildCFG(Fn, Body, &S.Context, Opts);
  if (!G)
    return;
  ASTContext &Ctx = S.Context;
  // In[b]: facts at block entry; Done marks blocks with a computed In.
  llvm::DenseMap<const CFGBlock *, TagFacts> In;
  llvm::DenseSet<const CFGBlock *> Done;
  llvm::SmallVector<const CFGBlock *, 16> Work;
  Done.insert(&G->getEntry());
  Work.push_back(&G->getEntry());
  auto Run = [&](const CFGBlock &B, TagFacts F, bool Report) {
    for (const CFGElement &E : B) {
      std::optional<CFGStmt> CS = E.getAs<CFGStmt>();
      if (!CS)
        continue;
      const Stmt *St = CS->getStmt();
      if (Report)
        if (const auto *DS = dyn_cast<DeclStmt>(St))
          (void)DS;
      {
        if (const auto *ME = dyn_cast<MemberExpr>(St)) {
          const auto *M = dyn_cast<FieldDecl>(ME->getMemberDecl());
          const RecordDecl *U = M ? M->getParent() : nullptr;
          StringRef Tag = taggedByName(U);
          // The union is reached through its field in the tagged struct.
          const auto *UnionME =
              Tag.empty() ? nullptr
                          : dyn_cast<MemberExpr>(ME->getBase()->IgnoreParenImpCasts());
          bool IsWrite = LHS.Writes.count(ME);
          std::optional<TagPath> P =
              UnionME ? structPath(UnionME->getBase()) : std::nullopt;
          if (UnionME && !P && Report)
            // Reached through something the analysis cannot follow (an
            // array element, a call result): it cannot know the tag.
            S.SafeCDiag(ME->getMemberLoc(), "union-member-untracked") << M;
          if (UnionME && P) {
              const FieldDecl *TagF = nullptr;
              const RecordDecl *Outer =
                  cast<FieldDecl>(UnionME->getMemberDecl())->getParent();
              for (const FieldDecl *Sib : Outer->fields())
                if (Sib->getName() == Tag)
                  TagF = Sib;
              if (TagF) {
                P->Fields.push_back(TagF);
                const TagValues *Known = lookupFact(F, *P);
                // Fine when every value the tag may hold names this member.
                TagValues Mine;
                std::string Want;
                whenValues(Ctx, U, [&](const FieldDecl *Mem, llvm::APSInt V,
                                       SourceLocation) {
                  if (Mem != M)
                    return;
                  Mine.push_back(V);
                  if (Want.empty()) {
                    Want = TagF->getType()->isBooleanType()
                               ? (V == 0 ? "false" : "true")
                               : toString(V, 10);
                    if (const auto *ET = TagF->getType()->getAs<EnumType>())
                      for (const EnumConstantDecl *EC :
                           ET->getDecl()->getDefinitionOrSelf()->enumerators())
                        if (llvm::APSInt::isSameValue(EC->getInitVal(), V))
                          Want = EC->getName().str();
                  }
                });
                bool Ok = Known && !Known->empty() &&
                          llvm::all_of(*Known, [&](const llvm::APSInt &V) {
                  return hasValue(Mine, V);
                });
                if (Ok && IsWrite)
                  for (auto &KV : F)
                    if (KV.first == *P)
                      KV.second.Written = true;
                bool Unwritten = Ok && !IsWrite && !Known->Written;
                if (Unwritten && Report)
                  S.SafeCDiag(ME->getMemberLoc(), "union-member-unwritten")
                      << M << Tag;
                if (!Ok && !Want.empty()) {
                  unsigned Hint = !TagF->getType()->isBooleanType() ? 0
                                  : Want == "true"                   ? 1
                                                                     : 2;
                  if (Report)
                    S.SafeCDiag(ME->getMemberLoc(), "union-member-unchecked")
                        << (IsWrite ? 1 : 0) << M << Tag << Want << Hint;
                }
              }
            }
        }
      }
      transfer(Ctx, St, F, Addr.Taken);
    }
    return F;
  };
  // Forward dataflow to a fixed point, then one reporting pass.
  unsigned Steps = 0;
  while (!Work.empty() && ++Steps < 10000) {
    const CFGBlock *B = Work.pop_back_val();
    TagFacts Out = Run(*B, In[B], /*Report=*/false);
    unsigned I = 0;
    for (const CFGBlock::AdjacentBlock &A : B->succs()) {
      const CFGBlock *Succ = A.getReachableBlock();
      unsigned Idx = I++;
      if (!Succ)
        continue;
      TagFacts EF = edgeFacts(Ctx, *B, Idx, Succ, Out);
      if (Done.insert(Succ).second) {
        In[Succ] = EF;
        Work.push_back(Succ);
        continue;
      }
      TagFacts M = meet(In[Succ], EF);
      if (!sameFacts(M, In[Succ])) {
        In[Succ] = M;
        Work.push_back(Succ);
      }
    }
  }
  for (const CFGBlock *B : *G)
    if (Done.count(B))
      Run(*B, In[B], /*Report=*/true);
}
