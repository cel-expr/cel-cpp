# Function overload resolution

A signature describes a declaration. An invocation supplies values. These have
different kinds of evidence, even when both are written using `cel::Type`.

* Descriptor identity and ordering preserve all metadata.
* Registration overlap is symmetric and scopes parameters per signature. It
  asks whether there is a common call. Two unrelated nullable payloads can
  accept the same `type(null)`. A concrete nested `type(T)` accepts any
  concrete type value. An open one constrains its variables.
* Registration preserves the historical structural comparison of ordinary
  opaque metadata. An opaque parameter cannot widen a separate parameter
  through wrapper or null conversion. Checker declarations can infer generic
  parameters inside opaque types. Runtime values match that metadata literally,
  except at a `type(...)` boundary. Only a real Optional provides a payload.
  An independently repeated argument can still have a common populated
  call when a structural comparison captured a literal name.
* For a type-level call, shallow checks and lazy candidate lookup may exclude
  only candidates that cannot pass the joint value check. A registration
  collision test is insufficient for this purpose. Kind-only selection keeps
  its legacy guards. Neither mode changes the planner's candidate priority.
* Runtime checks arguments in declaration order. Finish all observations of
  one parameter occurrence before binding the next. A definite mismatch skips
  later reads. A necessary iterator failure is propagated.
* A missing observation (empty list, map or optional) provides no binding.
  Conflicting ordinary elements remove evidence for their occurrence. A
  represented dyn or any, including a type value widened by a heterogeneous
  collection, binds the affected parameters to dyn. Failed inner joins
  roll back partial substitutions at the nearest type-value boundary.

## Joint matches and anonymous providers

Reconcile the two independently observed signatures by completing only
holes in their evidence. A dynamic element in one signature leaves the
other signature's fixed observations intact. For example, at `type(list(dyn))`
the signatures `(type(A), A, list(A))` and `(B, A, A)` can both accept two
copies of `[[1]]`. With `[1]` and `[]`, the second signature fixes the
missing element to int and the first requires a list.

Within an anonymous typed provider, prefer implementations with the same
binding pattern up to consistent renaming. Preserve literal names inside
ordinary opaque metadata. Check each candidate's actual arguments before
counting matches. Only when the first group has no matches can the provider
try other signatures. Multiple matches in a group are ambiguous. Named
lookup and ordering between providers remain unchanged.

## Dynamic calls

An empty container or a hypothetical top-level dyn is not by itself a
reason to reject distinct overloads. Preserve disjoint fixed shapes such as
`list(int)` and `list(string)`. In contrast, a nonempty collection of type
values can actually produce `type(dyn)` from concrete elements. Include
that possibility in overlap. A free represented parameter can also bind
dyn, but a later type value cannot repair an earlier contradiction.

The tests combine checker calls, registration in both orders, direct and
lazy dispatch, and preflight compared with a content check that bypasses it.
