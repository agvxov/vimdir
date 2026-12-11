# TODO
- [ ] fix failing test
- [ ] for vim in particular, the working dir should be the tree root
- [ ] allow for files with tab and newline by displaying them as already having record separator characters in their names
- [ ] complain to the C committee that nodiscard cannot be applied to function pointers
- [ ] if i touch a file that previously existed, what happens?

## Ideas
Accept multiple folders and individual files.

Accept input from stdin.
Could possibly be useful for big data.
Entries should not be (re)ordered.

Maybe do away with the default `rm` and require VIMDIRRM to be set
(while having some special value to signal `remove_all()`)?
