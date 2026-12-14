# Security policy

Fixes go into `main` and the latest release.

Do not open a public issue for a security problem. Report it on the
repository's **Security** tab (**Report a vulnerability**) with the affected
code and commit, a reproducing file or steps, what happens, your platform and
OpenUSD version. Expect an answer within two weeks.

Input files are untrusted. A malformed file that crashes a reader, reads out of
bounds, allocates without bound or hangs is a bug worth reporting. Readers do
not execute file content and read referenced files with the user's privileges.
Problems in `third_party/` are best reported upstream too.
