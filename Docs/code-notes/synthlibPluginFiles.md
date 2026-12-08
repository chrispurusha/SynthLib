# synthlibPluginFiles.c / .h

Files a plug-in finds relative to its own library, for a host that gives a plug-in no path of its own (the Akai MPC's VST2 host). Windows answers false: nothing there uses it yet.

## 1. The library's folder

`dladdr()` on any symbol of the plug-in names the library it was loaded from; the path is cut back `up` levels. On the MPC a library is `<drive>/VST2 Plugins/<folder>/VST/<name>.so`, so 2 is the plug-in's own folder (where its `Content/` is) and 4 is the drive.

## 2. A user's bank

`synthlib_plugin_user_bank()` looks in `<that folder>/<folder>` for `<name>.syx`, matching the name in any case: the MPC's drives may be case-sensitive and a user should not have to care. The plug-in passes its folder and its name, so the library names neither.

On the first call in a process it makes the folder if it is missing and writes a `Read Me.txt` explaining what goes there. It never overwrites one that exists (`"wx"`), and never fails the lookup because it could not write (a read-only drive). It lives outside the plug-in's own folder on purpose: an install or update replaces that folder whole, and would delete a bank put inside it.
