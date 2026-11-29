//===- SafeCOwnershipRules.h - Safe C's checks on declarations --*- C++ -*-===//
//
// The AST side of SafeCOwnership.cpp: what a type's marks mean, the library
// contract kinds, and FileRules, the checks on a whole file's declarations.
// Nothing here knows about CIR or the dataflow; FunctionCheck uses it through
// FileRules. Private to SafeCOwnership.cpp.
//
//===----------------------------------------------------------------------===//

#ifndef CLANG_LIB_CIR_FRONTENDACTION_SAFECOWNERSHIPRULES_H
#define CLANG_LIB_CIR_FRONTENDACTION_SAFECOWNERSHIPRULES_H

#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/SafeCTypes.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Sema/Sema.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSwitch.h"
#include <map>

namespace clang::safec_ownership {

inline StringRef pointerKind(QualType T) { return safec::pointerKind(T); }
inline bool isOwned(QualType T) { return pointerKind(T) == "owned"; }

/// Every level of a pointer to pointers is an owner.
inline bool ownedAtEveryLevel(QualType T) {
  while (const ArrayType *AT = T->getAsArrayTypeUnsafe())
    T = AT->getElementType();
  for (; T->isPointerType(); T = T->getPointeeType())
    if (!T->getPointeeType()->isFunctionType() && !isOwned(T))
      return false;
  return true;
}

//===----------------------------------------------------------------------===//
// Library contracts, by what a call does with pointers. A function whose
// prototype has no pointer needs none. Left out on purpose: strtok, va_list,
// and whatever keeps a pointer (putenv, setvbuf, pthread_create). A system
// header can give its own: see attrContract.
//===----------------------------------------------------------------------===//

enum class Lib {
  None,
  Frees,        // takes the owner in the first argument
  Owner,        // returns a new owner
  ZeroedOwner,  // the same, zero-filled
  Reads,        // accesses memory during the call only, returns no pointer
  InsideFirst,  // the same, and the result is null or inside the first argument
  InsideSecond, // the same, the second
  Callback,     // reads, and calls the function it is given during the call or,
                // when that takes no pointer, at any time
  EndOut,       // reads, and sets *arg 2 to null or inside the first argument
  OwnerOut,     // reads, and sets *arg 1 to a new owner, or null, or not at all
  Reallocs,     // takes the owner in the first argument, returns a new one
  Stops,        // never returns
  Static, // returns a pointer to storage that lives as long as the program
  UntilNextCall // returns a pointer into storage a later call may change
};

//===----------------------------------------------------------------------===//
// Checks on declarations, for a whole file
//===----------------------------------------------------------------------===//

class FileRules {
public:
  ASTContext &Ctx;
  Sema &S;
  std::string ResourceDir; // safec.h and the compiler's other headers
  FileRules(Sema &S, StringRef ResourceDir)
      : Ctx(S.Context), S(S), ResourceDir(ResourceDir) {}

  /// A library function's contract from its declaration: GCC's
  /// 'malloc(dealloc, index)' (glibc's headers use it) and Clang's
  /// 'ownership_returns/takes/holds'. Owner sets who may free the result;
  /// Frees sets the argument freed and its family.
  Lib attrContract(const FunctionDecl *F, unsigned &Arg,
                   SmallVectorImpl<std::string> &Closers, std::string &Family) {
    // Clang's ownership attributes name a family; "malloc" is free's.
    auto Fam = [](StringRef M) {
      return M == "malloc" ? std::string("free") : M.str();
    };
    bool Takes = false;
    for (const FunctionDecl *D : F->redecls()) {
      for (const auto *A : D->specific_attrs<RestrictAttr>())
        if (const FunctionDecl *Dealloc = deallocator(A))
          if (!llvm::is_contained(Closers, Dealloc->getName()))
            Closers.push_back(Dealloc->getName().str());
      for (const auto *A : D->specific_attrs<OwnershipAttr>()) {
        std::string M = Fam(A->getModule()->getName());
        if (A->getOwnKind() == OwnershipAttr::Returns) {
          if (!llvm::is_contained(Closers, M))
            Closers.push_back(M);
        } else if (A->args_size()) {
          Takes = true;
          Arg = A->args_begin()->getASTIndex();
          Family = M;
        }
      }
    }
    if (!Closers.empty())
      return Lib::Owner;
    if (Takes)
      return Lib::Frees;
    if (auto It = deallocs().find(F->getCanonicalDecl());
        It != deallocs().end()) {
      Arg = It->second;
      Family = F->getName().str();
      return Lib::Frees;
    }
    return Lib::None;
  }
  static const FunctionDecl *deallocator(const RestrictAttr *A) {
    const auto *E = dyn_cast_or_null<DeclRefExpr>(A->getDeallocator());
    return E ? dyn_cast<FunctionDecl>(E->getDecl()) : nullptr;
  }
  /// Every function some declaration in the file names as a deallocator, and
  /// the parameter it frees.
  const llvm::DenseMap<const FunctionDecl *, unsigned> &deallocs() {
    if (!Deallocs) {
      Deallocs.emplace();
      for (const Decl *D : Ctx.getTranslationUnitDecl()->decls())
        if (const auto *FD = dyn_cast<FunctionDecl>(D))
          for (const auto *A : FD->specific_attrs<RestrictAttr>())
            if (const FunctionDecl *Dealloc = deallocator(A))
              (*Deallocs)[Dealloc->getCanonicalDecl()] =
                  A->getDeallocatorPtrArgIndex().getASTIndex();
    }
    return *Deallocs;
  }
  std::optional<llvm::DenseMap<const FunctionDecl *, unsigned>> Deallocs;

  bool trusted(const FunctionDecl *FD) const {
    for (const FunctionDecl *R : FD->redecls())
      for (const auto *A : R->specific_attrs<AnnotateAttr>())
        if (A->getAnnotation() == "safec_trusted")
          return true;
    return false;
  }
  bool mine(const Decl *D) const {
    SourceManager &SM = Ctx.getSourceManager();
    if (D->getLocation().isInvalid() || SM.isInSystemHeader(D->getLocation()))
      return false;
    return ResourceDir.empty() ||
           !SM.getFilename(SM.getExpansionLoc(D->getLocation()))
                .starts_with(ResourceDir);
  }
  bool hasOwners(QualType T) const {
    T = Ctx.getBaseElementType(T).getCanonicalType();
    if (T->isPointerType() || T->isBlockPointerType())
      return true;
    if (const auto *AT = T->getAs<AtomicType>())
      return hasOwners(AT->getValueType());
    const RecordDecl *RD = T->getAsRecordDecl();
    RD = RD ? RD->getDefinition() : nullptr;
    // A library's struct holds the library's pointers.
    return RD && mine(RD) &&
           llvm::any_of(RD->fields(), [&](const FieldDecl *F) {
             return hasOwners(F->getType());
           });
  }
  /// Changing it could free something: it holds an owner or a borrow. (Not
  /// '_Static', '_Unchecked' or function pointers, which nothing frees.)
  bool canFree(QualType T) const {
    // (The marks are sugar on the type: read them before it is made canonical.)
    while (const auto *AT = Ctx.getAsArrayType(T))
      T = AT->getElementType();
    if (T->isFunctionPointerType())
      return false;
    if (T->isPointerType() || T->isBlockPointerType()) {
      StringRef K = pointerKind(T);
      return K != "static" && K != "unchecked";
    }
    T = T.getCanonicalType();
    if (const auto *AT = T->getAs<AtomicType>())
      return canFree(AT->getValueType());
    const RecordDecl *RD = T->getAsRecordDecl();
    RD = RD ? RD->getDefinition() : nullptr;
    if (RD && !mine(RD))
      return true;
    return RD && llvm::any_of(RD->fields(), [&](const FieldDecl *F) {
             return canFree(F->getType());
           });
  }
  void error(SourceLocation L, const Twine &Msg) {
    DiagnosticsEngine &D = Ctx.getDiagnostics();
    D.Report(L, D.getCustomDiagID(DiagnosticsEngine::Error, "%0")) << Msg.str();
  }
  void note(SourceLocation L, const Twine &Msg) {
    DiagnosticsEngine &D = Ctx.getDiagnostics();
    D.Report(L, D.getCustomDiagID(DiagnosticsEngine::Note, "%0")) << Msg.str();
  }

  /// A '_View' struct holds borrows, each as if it were a variable of its own:
  /// it lives in locals and parameters.
  const RecordDecl *view(QualType T) const {
    const RecordDecl *RD = T->getAsRecordDecl();
    RD = RD ? RD->getDefinition() : nullptr;
    if (RD && mine(RD))
      for (const auto *A : RD->specific_attrs<AnnotateAttr>())
        if (A->getAnnotation() == "safec_view")
          return RD;
    return nullptr;
  }
  static unsigned pointersIn(const RecordDecl *RD) {
    return llvm::count_if(RD->fields(), [](const FieldDecl *F) {
      return F->getType()->isPointerType() &&
             !F->getType()->isFunctionPointerType();
    });
  }
  /// A view reached through a pointer, or in an array.
  bool indirectView(QualType T) const {
    bool Through = false;
    for (;; Through = true) {
      if (T->isPointerType())
        T = T->getPointeeType();
      else if (const ArrayType *AT = T->getAsArrayTypeUnsafe())
        T = AT->getElementType();
      else
        return Through && view(T);
    }
  }
  /// Changing a view with one pointer is 'x = f(x)': the pointer it leaves with
  /// is inside the one it came with.
  bool changesView(QualType T) const {
    return T->isPointerType() && !T->getPointeeType().isConstQualified() &&
           view(T->getPointeeType());
  }
  bool constViewPointer(QualType T) const {
    return T->isPointerType() && T->getPointeeType().isConstQualified() &&
           view(T->getPointeeType());
  }

  /// Constant at every level, so its pointers are the ones it was initialized
  /// with, and those are addresses of globals and literals.
  bool isTable(QualType T) const {
    QualType E = Ctx.getBaseElementType(T);
    if (!E.isConstQualified())
      return false;
    if (E->isPointerType())
      return !E->getPointeeType()->isPointerType() &&
             !E->isFunctionPointerType() && !isOwned(E) &&
             !hasOwners(E->getPointeeType());
    const RecordDecl *RD = E->getAsRecordDecl();
    RD = RD ? RD->getDefinition() : nullptr;
    return RD && mine(RD) && !RD->isUnion() &&
           llvm::all_of(RD->fields(), [&](const FieldDecl *F) {
             return !hasOwners(F->getType()) ||
                    pointerKind(F->getType()) == "static";
           });
  }

  /// What a function type promises about its pointers; nothing if it has no
  /// rule.
  std::optional<SmallVector<std::string, 4>>
  marks(const FunctionProtoType *P) const {
    if (!P || P->isVariadic())
      return std::nullopt;
    SmallVector<std::string, 4> Out;
    auto Add = [&](QualType T) {
      if (indirectView(T))
        return false;
      if (T->isPointerType() ? T->getPointeeType()->isPointerType() ||
                                   T->isFunctionPointerType()
                             : hasOwners(T))
        return false;
      Out.push_back(pointerKind(T).str());
      return true;
    };
    for (QualType T : P->getParamTypes())
      if (!Add(T))
        return std::nullopt;
    if (!Add(P->getReturnType()))
      return std::nullopt;
    return Out;
  }
  /// The address of an '_Unchecked' pointer, where any pointer may be put.
  static bool pointsToUnchecked(QualType T) {
    return T->isPointerType() && T->getPointeeType()->isPointerType() &&
           !T->getPointeeType()->getPointeeType()->isPointerType() &&
           pointerKind(T->getPointeeType()) == "unchecked";
  }
  /// `char *_Static const *`: pointers that live as long as the program, which
  /// nothing changes through this. Main's arguments can be passed as one.
  static bool pointsToStatic(QualType T) {
    return T->isPointerType() && T->getPointeeType()->isPointerType() &&
           T->getPointeeType().isConstQualified() &&
           T->getPointeeType()->getPointeeType()->isAnyCharacterType() &&
           pointerKind(T->getPointeeType()) == "static";
  }
  static const FunctionProtoType *pointedProto(QualType T) {
    return T->isFunctionPointerType()
               ? T->getPointeeType()->getAs<FunctionProtoType>()
               : nullptr;
  }

  /// A struct whose pointers are all functions or '_Static' can be shared: a
  /// store to one is checked wherever it is.
  bool isShareable(QualType T) const {
    T = Ctx.getBaseElementType(T);
    if (T->isPointerType())
      return false;
    const RecordDecl *RD = T->getAsRecordDecl();
    RD = RD ? RD->getDefinition() : nullptr;
    return RD && mine(RD) && !RD->isUnion() &&
           llvm::all_of(RD->fields(), [&](const FieldDecl *F) {
             QualType FT = F->getType(), E = Ctx.getBaseElementType(FT);
             return !hasOwners(FT) || isShareable(FT) ||
                    (E->isFunctionPointerType() && marks(pointedProto(E))) ||
                    (pointerKind(FT) == "unchecked" && E->isPointerType() &&
                     !E->getPointeeType()->isPointerType()) ||
                    (pointerKind(FT) == "static" && E->isPointerType() &&
                     !hasOwners(E->getPointeeType()));
           });
  }
  /// An initializer runs in no function body: the functions it names.
  void initializer(const Expr *Init) {
    struct Names : RecursiveASTVisitor<Names> {
      FileRules &R;
      llvm::SmallPtrSet<const Expr *, 4> Called;
      explicit Names(FileRules &R) : R(R) {}
      bool VisitCallExpr(CallExpr *C) {
        Called.insert(C->getCallee()->IgnoreParenImpCasts());
        return true;
      }
      bool VisitDeclRefExpr(DeclRefExpr *E) {
        if (Called.contains(E))
          return true;
        const auto *F = dyn_cast<FunctionDecl>(E->getDecl());
        if (F && (!R.mine(F) || F->getBuiltinID()))
          R.error(E->getExprLoc(),
                  "a library's prototype says nothing of what it "
                  "frees; write a small function that calls it");
        return true;
      }
    } W(*this);
    if (Init)
      W.TraverseStmt(const_cast<Expr *>(Init));
  }

  /// (With one member there is nothing to confuse it with.)
  static bool inUnion(const FieldDecl *F) {
    const RecordDecl *RD = F->getParent();
    return RD->isUnion() &&
           std::distance(RD->field_begin(), RD->field_end()) > 1;
  }
  void field(const FieldDecl *F) {
    QualType T = F->getType(), E = Ctx.getBaseElementType(T);
    if (view(E) || indirectView(T))
      return error(F->getLocation(),
                   "a '_View' lives only in locals and parameters; "
                   "keep its fields here as owners or indexes");
    if (view(Ctx.getCanonicalTagType(F->getParent()))) {
      bool Plain = T->isFunctionPointerType()
                       ? marks(pointedProto(T)).has_value()
                       : T->isPointerType() && pointerKind(T).empty() &&
                             !T->getPointeeType()->isPointerType();
      if (hasOwners(T) && !Plain)
        error(F->getLocation(),
              "a '_View' holds borrows and numbers; a pointer here "
              "has no mark and does not point to a pointer");
      return;
    }
    if (!E->isPointerType()) {
      if (inUnion(F) && hasOwners(E))
        error(F->getLocation(), "a union holding owners has no checked access; "
                                "use one field per member");
      return;
    }
    if (E->isFunctionPointerType() && !inUnion(F)) {
      if (!marks(pointedProto(E)))
        error(F->getLocation(), "this function pointer's type has no rule: its "
                                "parameters may not be pointers to pointers, "
                                "function pointers, '...' or structs that own "
                                "memory");
    } else if (inUnion(F))
      error(F->getLocation(), "a union holding pointers has no checked access; "
                              "use one field per member");
    else if (pointerKind(T) == "static" && !hasOwners(E->getPointeeType()))
      return;
    else if (pointerKind(T) == "unchecked" &&
             !E->getPointeeType()->isPointerType())
      return;
    else if (!ownedAtEveryLevel(T))
      error(F->getLocation(),
            "'" + F->getNameAsString() +
                "' stores a borrow, which nothing can end when its owner does; "
                "if it frees what it points to declare it '_Owned', if it is a "
                "literal or a global '_Static', otherwise "
                "pass the pointer as a parameter or keep an index; a back "
                "pointer may be '_Unchecked'");
  }
  void global(const VarDecl *V) {
    if (V->hasInit())
      initializer(V->getInit());
    if (!hasOwners(V->getType()) || isTable(V->getType()) ||
        isShareable(V->getType()))
      return;
    bool Pointers = Ctx.getBaseElementType(V->getType())->isPointerType();
    error(V->getLocation(), "'" + V->getNameAsString() +
                                "' is shared by the whole program and holds a "
                                "pointer" +
                                (Pointers ? "; if it never changes put 'const' "
                                            "after the '*', otherwise keep it"
                                          : "; keep it") +
                                " in a struct that main owns and pass that");
  }
  void function(const FunctionDecl *FD) {
    auto Bad = [&](SourceLocation L, const Twine &M) { error(L, M); };
    QualType R = FD->getReturnType();
    if (R->isPointerType() && R->getPointeeType()->isPointerType())
      Bad(FD->getLocation(),
          "returns a pointer to a pointer, which has no rule; "
          "return the inner pointer");
    if (R->isPointerType() && pointerKind(R) == "static" &&
        hasOwners(R->getPointeeType()))
      Bad(FD->getLocation(),
          "a '_Static' result points to nothing that owns memory");
    auto IsBorrow = [&](QualType T) {
      return view(T) || (T->isPointerType() && !T->isFunctionPointerType() &&
                         !isOwned(T) && pointerKind(T) != "unchecked" &&
                         pointerKind(T) != "static");
    };
    auto First = llvm::find_if(FD->parameters(), [&](const ParmVarDecl *P) {
      return IsBorrow(P->getType());
    });
    if (indirectView(R))
      Bad(FD->getLocation(),
          "a pointer to a '_View' is not returned; return the "
          "'_View' itself");
    else if (const RecordDecl *V = view(R);
             V && (pointersIn(V) != 1 || First == FD->param_end()))
      Bad(FD->getLocation(),
          "a '_View' is returned only if it has one pointer, which "
          "comes from the first parameter that is not '_Owned'");
    if (IsBorrow(R) && pointerKind(R) != "static" && First != FD->param_end()) {
      QualType T = (*First)->getType();
      const RecordDecl *V = view(T->isPointerType() ? T->getPointeeType() : T);
      if (V && pointersIn(V) != 1)
        Bad(FD->getLocation(),
            "which pointer of the '_View' the result comes from "
            "cannot be told; pass that pointer");
    }
    if (!R->isPointerType() && hasOwners(R) && !view(R))
      Bad(FD->getLocation(),
          "a struct that owns memory is returned by value, "
          "which copies its owners; fill one through a pointer");
    for (const ParmVarDecl *P : FD->parameters()) {
      QualType T = P->getType();
      if (T->isFunctionPointerType()) {
        if (!marks(pointedProto(T)))
          Bad(P->getLocation(), "this function pointer's type has no rule: its "
                                "parameters may not be pointers to pointers, "
                                "function pointers, '...' or structs that own "
                                "memory");
      } else if (T->isPointerType() && T->getPointeeType()->isPointerType() &&
                 !pointsToUnchecked(T) && !pointsToStatic(T) && !FD->isMain())
        Bad(P->getLocation(), "a pointer to a pointer parameter has no rule; "
                              "pass the struct that holds the pointer");
      else if (T->isPointerType() && pointerKind(T) == "static" &&
               hasOwners(T->getPointeeType()))
        Bad(P->getLocation(),
            "a '_Static' parameter points to nothing that owns "
            "memory");
      else if (changesView(T)) {
        unsigned Changed =
            llvm::count_if(FD->parameters(), [&](const ParmVarDecl *Q) {
              return changesView(Q->getType());
            });
        // (With several pointers, only its numbers change.)
        if (pointersIn(view(T->getPointeeType())) == 1 &&
            (Changed > 1 ||
             (!isOwned(R) && (R->isPointerType() || hasOwners(R)))))
          Bad(P->getLocation(),
              "a function that changes a '_View' changes one, and "
              "returns a number, an owner or nothing");
        else if (T->getNullability() == NullabilityKind::Nullable)
          Bad(P->getLocation(),
              "a '_View' that is changed is always there; remove "
              "'_Nullable'");
      } else if (indirectView(T) && !constViewPointer(T))
        Bad(P->getLocation(), "a '_View' is passed by value or as a pointer");
      else if (!T->isPointerType() && hasOwners(T) && !view(T))
        Bad(P->getLocation(), "a struct that owns memory is passed by value, "
                              "which copies its owners; pass a pointer");
    }
    if (const FunctionDecl *Prev = FD->getPreviousDecl())
      if (pointerKind(Prev->getReturnType()) != pointerKind(R))
        Bad(FD->getLocation(),
            "an earlier declaration marks the result differently");
    if (const FunctionDecl *Prev = FD->getPreviousDecl())
      for (unsigned I = 0; I < FD->getNumParams() && I < Prev->getNumParams();
           ++I)
        if (pointerKind(FD->getParamDecl(I)->getType()) !=
            pointerKind(Prev->getParamDecl(I)->getType()))
          Bad(FD->getParamDecl(I)->getLocation(),
              "an earlier declaration marks this parameter differently");
  }

  struct Local {
    const VarDecl *VD;
    std::string Scope;
  };

  /// Checks a body, and lists its variables with the blocks they live in.
  llvm::StringMap<SmallVector<Local, 1>> body(const FunctionDecl *FD) {
    struct Walk : RecursiveASTVisitor<Walk> {
      FileRules &R;
      llvm::StringMap<SmallVector<Local, 1>> Locals;
      std::string Scope = "/";
      unsigned Next = 0;
      explicit Walk(FileRules &R) : R(R) {}
      bool TraverseStmt(Stmt *St) {
        if (!St || !isa<CompoundStmt, ForStmt, IfStmt, WhileStmt, SwitchStmt,
                        DoStmt, StmtExpr>(St))
          return RecursiveASTVisitor::TraverseStmt(St);
        size_t Size = Scope.size();
        Scope += std::to_string(++Next) + "/";
        bool Ok = RecursiveASTVisitor::TraverseStmt(St);
        Scope.resize(Size);
        return Ok;
      }
      bool VisitVarDecl(VarDecl *V) {
        if (isa<ParmVarDecl>(V))
          return true;
        Locals[V->getName()].push_back({V, Scope});
        QualType T = V->getType(), E = R.Ctx.getBaseElementType(T);
        if (V->hasInit() &&
            (V->hasGlobalStorage() || T->isRecordType() || T->isArrayType()))
          R.initializer(V->getInit());
        if (V->hasGlobalStorage() && (R.isTable(T) || R.isShareable(T)))
          return true;
        if (V->isStaticLocal() && R.hasOwners(T))
          R.error(V->getLocation(),
                  "a static local holding a pointer has no rule; "
                  "pass it as a parameter");
        if (E->isFunctionPointerType() &&
            (T->isArrayType() || !R.marks(pointedProto(E))))
          R.error(V->getLocation(), "this function pointer's type has no rule; "
                                    "call the function by name");
        if (R.indirectView(T))
          R.error(V->getLocation(),
                  "a '_View' is not kept in an array or behind a "
                  "pointer; use the variable itself");
        if (V->hasAttr<CleanupAttr>())
          R.error(V->getLocation(), "'cleanup' has no ownership rule; free it "
                                    "by name");
        bool Nested =
            E->isPointerType() &&
            (T->isArrayType() || E->getPointeeType()->isPointerType());
        if (Nested && !ownedAtEveryLevel(T))
          R.error(V->getLocation(),
                  "this holds pointers that are not owners, "
                  "which nothing can end when their owner does");
        return true;
      }
      bool VisitCompoundLiteralExpr(CompoundLiteralExpr *E) {
        R.initializer(E->getInitializer());
        return true;
      }
      bool VisitCallExpr(CallExpr *C) {
        const FunctionDecl *F = C->getDirectCallee();
        if (F && (F->getBuiltinID() == Builtin::BI__builtin_unreachable ||
                  F->getBuiltinID() == Builtin::BI__builtin_assume))
          R.error(C->getExprLoc(),
                  "this is believed, not checked; call 'abort()' "
                  "where the program must not get to");
        return true;
      }
      bool VisitCStyleCastExpr(CStyleCastExpr *C) {
        // Bounds checks contain casts the compiler made up, with no '(' of
        // their own.
        SourceLocation L =
            R.Ctx.getSourceManager().getSpellingLoc(C->getBeginLoc());
        bool Invalid = false;
        const char *P = R.Ctx.getSourceManager().getCharacterData(L, &Invalid);
        // '(char *)malloc(n)' says nothing new.
        const Expr *From = C->getSubExpr()->IgnoreParenImpCasts();
        if (From->getType()->isVoidPointerType() && isa<CallExpr>(From))
          return true;
        // Between numbers, nothing is owned (bounds and alignment are checked
        // elsewhere).
        QualType Bytes = From->getType()->isArrayType()
                             ? R.Ctx.getBaseElementType(From->getType())
                             : From->getType()->getPointeeType();
        if (!Bytes.isNull() && Bytes->isArithmeticType() &&
            C->getType()->isPointerType() &&
            (C->getType()->getPointeeType()->isArithmeticType() ||
             C->getType()->isVoidPointerType()))
          return true;
        if (C->getType()->isPointerType() && !Invalid && *P == '(' &&
            !C->getSubExpr()->isNullPointerConstant(
                R.Ctx, Expr::NPC_ValueDependentIsNotNull))
          R.error(C->getExprLoc(),
                  "a pointer cast has no ownership rule; declare "
                  "the pointer with the type it has, or cast in a "
                  "small function marked '_Trusted'");
        return true;
      }
    } W(*this);
    W.TraverseStmt(FD->getBody());
    return std::move(W.Locals);
  }
};

} // namespace clang::safec_ownership

#endif
