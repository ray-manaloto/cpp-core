# Test framework

- **The test framework's module variant is not used.** `import ut;` makes the `std` module
  reachable in the test translation unit and GCC 16 then collides with the standard headers the
  test file needs.
