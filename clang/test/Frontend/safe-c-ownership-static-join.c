// A pointer that is a borrow of one field on one path and static data on the
// other ('c ? text_str(&e->msg) : STR("")') is still a borrow of that field only:
// another field may change, the same one may not. (For a view; see below for a
// plain pointer.)
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _View __attribute__((annotate("safec_view")))
struct buf { char *_Owned _Nullable p; };
struct ed { struct buf msg; struct buf out; };
struct _View sv { const char *_Nullable p; };
const char *_Nullable peek(const struct buf *b);
struct sv view(const struct buf *b);
void put(struct buf *b, const char *_Nullable s);
void grow(struct buf *b);
void read1(const char *_Nullable s);

// Known false positive: a plain pointer through '?:' joins at a block argument,
// where the call it came from exists on one path only, so the join falls back to
// all of 'e'. Rejecting is safe; a view (below) or an if/else works.
void pointer_other_field(struct ed *e, int c) {
  const char *_Nullable s = c ? peek(&e->msg) : "keys";
  put(&e->out, s); // expected-error {{two arguments of 'put' reach the same owner}}
}
void view_other_field(struct ed *e, int c) {
  struct sv s;
  if (c)
    s = view(&e->msg);
  else
    s.p = "keys";
  put(&e->out, s.p);
}
void pointer_same_field(struct ed *e, int c) {
  const char *_Nullable s = c ? peek(&e->msg) : "keys";
  put(&e->msg, s); // expected-error {{two arguments of 'put' reach the same owner}}
}
void view_same_field(struct ed *e, int c) {
  struct sv s;
  if (c)
    s = view(&e->msg);
  else
    s.p = "keys";
  put(&e->msg, s.p); // expected-error {{two arguments of 'put' reach the same owner}}
}
void pointer_after_change(struct ed *e, int c) {
  const char *_Nullable s = c ? peek(&e->msg) : "keys";
  grow(&e->msg);
  read1(s); // expected-error {{after the call to 'grow'}}
  // expected-note@-3 {{'s' points into what 'e' owns from here}}
  // expected-note@-3 {{'grow' may change what 'e' owns}}
  // expected-note@-3 {{get 's' again}}
}
void view_after_change(struct ed *e, int c) {
  struct sv s;
  if (c)
    s = view(&e->msg);
  else
    s.p = "keys";
  grow(&e->msg);
  read1(s.p); // expected-error {{after the call to 'grow'}}
  // expected-note@-5 {{'s.p' points into what 'e' owns from here}}
  // expected-note@-3 {{'grow' may change what 'e' owns}}
  // expected-note@-3 {{get 's.p' again}}
}
void other_field_change_keeps_it(struct ed *e, int c) {
  struct sv s;
  if (c)
    s = view(&e->msg);
  else
    s.p = "keys";
  grow(&e->out);
  read1(s.p);
}
