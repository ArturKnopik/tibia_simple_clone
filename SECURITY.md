# Security policy

Please do not open public issues for security problems (authentication, password handling, protocol parsing,
Lua sandbox escapes). Report them privately through GitHub's "Report a vulnerability" (Security tab) of this
repository. Include steps to reproduce and the affected commit.

Known limitation: the login is not encrypted yet (TLS is planned) – do not expose the server beyond a trusted
local network.
