# Samba Shares

A small desktop app for Omarchy that shares a folder over Samba in a few
keystrokes: pick the folder, name the share, choose who gets in.

![The app with a few shares](screenshot.png)

## What it does

- Lists the shares in `/etc/samba/smb.conf`, with their folder and access.
- **N** shares a folder: choose it with the desktop's own folder picker, name
  it, and switch guest access and read-only on or off per share.
- **E** edits a share (its folder, name, and access), **X** removes one.
  Removing a share never touches the folder or its files.
- Guest shares are mapped to the guest account (`map to guest = Bad User`) and
  use `force user` so files stay reachable; password shares are limited with
  `valid users` to your Samba account, whose password the app can set too.
- Shows `smb://<address>/<share>` for the selected share, ready to copy.
- `smbshare <folder>` starts with the share dialog ready for that folder, so
  a file manager can wire it into its context menu (Strata's custom actions
  do exactly that).

Changes to `/etc/samba/smb.conf` need root. The app never asks for your
password itself: it hands the generated config to `pkexec smbshare --apply`,
which polkit authenticates. That root step keeps a timestamped backup
(`smb.conf.bak-…`, the last five kept), writes the file atomically, and
restarts `smb.service`. Nothing is written if the write fails.

## Shortcuts

| Key       | Action                                      |
| --------- | ------------------------------------------- |
| N, Space  | Share a folder                              |
| Up, Down  | Choose a share                              |
| Return    | Open the share's folder                     |
| E         | Edit the selected share                     |
| X         | Remove the selected share                   |
| ?         | Show or hide the shortcuts                  |
| Q         | Quit                                        |

Inside a dialog, Enter accepts and Escape cancels. The shortcuts are listed in
the app on **?**.

## Install

The package lives in [omacom/omarchy-pkgs](https://github.com/omacom/omarchy-pkgs)
as `smbshare`. To try a build in the launcher first:

```sh
bin/build
cmake --install build --prefix ~/.local
```

## Development

```sh
bin/build   # builds into build/
bin/test    # builds, then runs the tests offscreen
```

`SMBSHARE_CONFIG=/path/to/smb.conf` points the app at another Samba config, so
you can try it (or take screenshots) without touching the real one.

The tests cover the smb.conf parser and editor, the root-side applier, the
backend against a temporary config (with a script standing in for `pkexec`),
the theme, the translator, the catalogs, and the real window driven by keys.

## Notes and limits

- Only the main `smb.conf` is edited; `include =`d files are left alone.
- Opening the firewall and network discovery (Avahi, NetBIOS) are outside the
  app; Samba itself and the `smb` service are what it manages.
- Danish is the only shipped translation besides English for now; the
  translator follows Omarchy's language setting.
