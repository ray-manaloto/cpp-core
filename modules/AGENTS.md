# Module boundaries

- **The module interface stays free of the C++ standard library.** A module's global module
  fragment is copied into every importing translation unit, and two copies of a standard header
  collide. (That is the observed failure mode, not the standard's rule — see `DEF-3` in
  [Audit Bundle → Open Items](../okf-bundles/audit/open-items.md#def-defects--8-items).)

- **`modules/logging/format.hpp` is private.** It is the module's own formatter; it is not in the
  public interface and it does not enter the module's purview.
