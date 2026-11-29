# NightCode-branded Windows file-type icons

These `.ico` files are generated from the VS Code `resources/win32` set by
`tools/replace-vscode-logo.py`.  The VS Code badge is replaced with the
NightCode logo (`16.png`, `32.png`, `48.png` at the repository root) while the
rest of each frame is preserved.

- Frames below 64 px have no app badge and are copied untouched.
- 64 px frames use `16.png`; 96/128 px frames use `32.png`; 256 px frames use
  `48.png`.
- The 256 px frame remains PNG-compressed; smaller modified frames are
  re-encoded as bottom-up 32 bpp DIBs with an AND mask, matching the ICO format
  Windows expects.

The base VS Code artwork is MIT-licensed; see `../vscode/NOTICE.md`.
