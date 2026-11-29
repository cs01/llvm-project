// Function pointers and '_Unchecked' pointers in structs.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _Static [[clang::annotate_type("safec_static")]]
#define _Unchecked [[clang::annotate_type("safec_unchecked")]]
#define _Trusted __attribute__((annotate("safec_trusted")))
#define __single __attribute__((__single__))
#define _Take(p) __builtin_safec_take(p)
void free(void *_Nullable);
struct node { int v; struct node *_Owned _Nullable next; };
struct list { struct node *_Owned _Nullable head; };
// Frees a node and the rest of its list.
static void node_free(struct node *_Owned _Nullable n) {
  if (!n)
    return;
  node_free(_Take(n->next));
  free(n);
}

// Accepted.
struct ops { int (*add)(int, int); const char *_Static name; };
static int plus(int a, int b) { return a + b; }
static int minus(int a, int b) { return a - b; }
static const struct ops table[] = {{plus, "plus"}, {minus, "minus"}};
static struct ops current = {plus, "plus"};
int run(int i) {
  struct ops local = {minus, "minus"};
  int (*f)(int, int) = table[i].add;
  current.add = f;
  current.name = local.name;
  return current.add(1, 2) + local.add(3, 4);
}
struct tree {
  struct tree *_Owned _Nullable kid;
  struct tree *_Unchecked _Nullable up;
  int v;
};
// Frees a tree: its kid first.
static void tree_free(struct tree *_Owned _Nullable t) {
  if (!t)
    return;
  tree_free(_Take(t->kid));
  free(t);
}
_Trusted int up_value(const struct tree *_Unchecked _Nullable u) { return u ? u->v : 0; }
void attach(struct tree *p, struct tree *_Owned k) {
  k->up = p;
  tree_free(_Take(p->kid));
  p->kid = k;
}
int parent_is(const struct tree *t, const struct tree *p) {
  struct tree *_Unchecked _Nullable up = t->up;
  return up == p ? up_value(up) : 0;
}

// Out parameters: any pointer may be put there, and only there.
int position(const struct node *n, const struct node *_Unchecked _Nullable *_Nullable end) {
  if (end)
    *end = n;
  return n->v;
}
int handed_on(const struct node *n, const struct node *_Unchecked _Nullable *_Nullable end) {
  const struct node *__single _Unchecked _Nullable mine = 0;
  return position(n, end) + position(n, &mine) + position(n, 0) + (mine == n);
}

// The first time round the loop, 'last' is null: an error there is not final.
void last_node(struct list *l) {
  struct node *_Nullable last = 0;
  for (struct node *_Nullable c = l->head; c; c = c->next)
    last = c;
  if (last)
    node_free(_Take(last->next));
}
void copy_ops(struct ops *a, const struct ops *b) { *a = *b; }
struct tree *_Unchecked _Nullable parent(const struct tree *t) { return t->up; }

// Rejected.
int round_again(struct list *l, int k) {
  struct node *_Nullable p = 0;
  while (k--) {
    if (p) // expected-error {{after '_Take' on line}} expected-note {{get 'p' again from 'l' after '_Take'}}
      return p->v;
    p = l->head; // expected-note {{'p' points into what 'l' owns from here}}
    node_free(_Take(l->head)); // expected-note {{'_Take' may change what 'l' owns, which can move or free what 'p' points to}}
  }
  return 0;
}
void clear(struct node *_Unchecked _Nullable *o) { *o = 0; }
void owner_slot(struct list *l) {
  clear(&l->head); // expected-error {{this takes the address of an '_Unchecked' variable}}
}
struct lists { void (*f)(struct list *); };
int changes(struct lists *o, struct list *l) {
  struct node *_Nullable n = l->head; // expected-note {{'n' points into what 'l' owns from here}}
  o->f(l); // expected-note {{the function pointer may change what 'l' owns, which can move or free what 'n' points to}}
  return n ? n->v : 0; // expected-error {{after the call to 'the function pointer' on line}} expected-note {{get 'n' again from 'l' after the call}}
}
int followed(struct tree *t) {
  struct tree *_Unchecked _Nullable up = t->up;
  if (!up) return 0;
  return up->v; // expected-error {{an '_Unchecked' pointer is followed only inside a '_Trusted' function}}
}
void laundered(struct tree *t) {
  struct tree *_Nullable up = t->up; // expected-error {{an '_Unchecked' pointer is followed only}}
}
void freed(struct tree *t) {
  free(t->up); // expected-error {{this is a borrow, not an owner}}
}
void owned(struct tree *t) {
  tree_free(_Take(t->kid));
  t->kid = t->up; // expected-error {{this is a borrow, not an owner}}
}
void stale(struct tree *t, struct tree *_Owned p) {
  tree_free(p); // expected-note {{'p' is passed to 'tree_free' here}}
  t->up = p; // expected-error {{copied after it was passed to 'tree_free' on line}}
}
int param(int *_Unchecked p) {
  return *p; // expected-error {{an '_Unchecked' pointer is followed only}}
}
// A jump past a declaration: the variable may be unset.
int jumped_over(struct list *l, int c) {
  struct node *_Nullable p = l->head; // expected-note {{'p' points into what 'l' owns from here}}
  if (c)
    goto out;
  node_free(_Take(l->head)); // expected-note {{'_Take' may change what 'l' owns, which can move or free what 'p' points to}}
  int k = 3;
  c = k;
out:
  return p ? p->v : c; // expected-error {{'p' is tested after '_Take' on line}} expected-note {{get 'p' again from 'l' after '_Take'}}
}
int cleanup_label(int c, struct node *_Owned n) {
  int r = 0;
  if (c)
    goto done;
  int k = 2;
  r = k;
done:
  node_free(n);
  return r;
}
unsigned long address(const struct node *n) { return (unsigned long)n; }
struct tree *_Unchecked _Nullable parent_or_null(const struct tree *_Nullable t) { return t ? t->up : 0; }
int either(struct tree *t, struct tree *u, int c) {
  struct tree *_Nullable p = c ? u : t->up; // expected-error {{an '_Unchecked' pointer is followed only}}
  return p ? p->v : 0;
}
