# Installing the render server (zenith-render)

Zenith Web's external rendering (DESIGN D119, [d119-remote-render.md](d119-remote-render.md)) needs a render server on
a faster machine of the home network. This page says how to put it there. It needs only Firefox besides itself.

## What it is

`zenith-render` is one program file (no libraries to install). It starts Firefox without a window when an Amiga
connects, and lets it go 5 minutes after the last one leaves. It listens on TCP port **8119** (`-listen` changes it)
and answers only an Amiga that knows its **token**, a long random password it makes at its first start.

```
zenith-render [-listen ADDR:PORT] [-token-file FILE] [-firefox PATH] [-data DIR] [-sessions N] [-private]
              [-sound auto|off] [-v]
zenith-render -show-token        the token (made when there is none)
zenith-render -ping HOST[:PORT]  the round trip to a server, as the browser measures it
zenith-render -version
```

- `-data DIR`: Firefox's profile (its cookies: logins typed on pages stay, as in a real browser) and the token.
  Default: `~/.local/share/zenith-render` (Linux), `%LOCALAPPDATA%\zenith-render` (Windows),
  `~/Library/Application Support/zenith-render` (macOS), `/data` (Docker); or `ZENITH_RENDER_DATA`.
- The token: `ZENITH_RENDER_TOKEN` in the environment wins; else the file `-token-file` (default `DATA/token`), made
  with a random token and mode 600 when missing, its text printed once in the log.
- `-sessions N`: Amigas served at once (4). `-private`: each session its own cookies, gone when it ends.
- `-firefox PATH`: Firefox's program, when it is not on PATH or in the usual place.
- `-sound auto|off` (D124): the pages' sound for the Amigas. `auto` (the default) makes a PulseAudio null sink of the
  server's own (`zenith-render-PID`; it never becomes the PC's default sink, and is removed when the server ends) and
  lets Firefox play into it; a session that asks gets what plays there, recorded with `parec`. It needs PulseAudio or
  PipeWire's pulse server and the tools `pactl` and `parec` (Debian/Ubuntu: `pulseaudio-utils`; Arch: `libpulse`).
  With no sound server running (a service without a desktop, Docker), a private `pulseaudio` is started if installed.
  One Amiga hears the sound at a time (the first that asks); `-sessions 1` keeps other sessions' pages from being heard
  on it. Windows and macOS: silent (not built yet).
- Downloads (D124) go to `DATA/downloads` while Firefox fetches them and are streamed to the Amiga; files the Amiga
  sends to a page wait in `DATA/uploads` until its session ends. Both are removed by the server.
- It refuses to listen beyond 127.0.0.1 without a token.

## Building it

From the repository's `remote/` folder, with Go 1.22 or newer (no other module is fetched):

```
CGO_ENABLED=0 go build -trimpath -ldflags="-s -w" -o zenith-render .                        # this machine
CGO_ENABLED=0 GOOS=linux   GOARCH=arm64 go build -trimpath -ldflags="-s -w" -o zenith-render-linux-arm64 .
CGO_ENABLED=0 GOOS=windows GOARCH=amd64 go build -trimpath -ldflags="-s -w" -o zenith-render.exe .
CGO_ENABLED=0 GOOS=darwin  GOARCH=arm64 go build -trimpath -ldflags="-s -w" -o zenith-render-macos .
```

`go test ./...` runs its own tests (the codings, the frames, a scroll); `tools/render-host-test.sh` runs it against
Firefox and a test page.

## Linux: a user service (systemd)

```
install -Dm755 zenith-render ~/.local/bin/zenith-render
install -Dm644 remote/dist/zenith-render.service ~/.config/systemd/user/zenith-render.service
systemctl --user daemon-reload
systemctl --user enable --now zenith-render
loginctl enable-linger "$USER"          # keeps it running when nobody is logged in
zenith-render -show-token -token-file ~/.config/zenith-render/token
```

The unit reads the token from `~/.config/zenith-render/token` (made with mode 600 at the first start), keeps Firefox's
profile in `~/.local/share/zenith-render`, limits the service to 3 GB of memory and restarts it if it fails. Its log:
`journalctl --user -u zenith-render`. Firefox comes from the system's packages.

## Docker (a NAS, Portainer)

The image builds on whatever machine runs it (x86-64 or ARM: nothing in it names one) and carries Debian's Firefox
(ESR) and fonts. It runs as a user without root.

```
cd remote
docker build -f dist/Dockerfile -t zenith-render .
docker compose -f dist/compose.yaml up -d                 # or Portainer: Stacks, Add stack, paste compose.yaml
docker logs zenith-render                                  # the token, when none was given
```

The token: set `ZENITH_RENDER_TOKEN` in the stack's environment, or mount a file as `/data/token`, or let the
container make one in its volume (`/data`) and read it from the log. The port is 8119. `shm_size: 512m` in the compose
file matters: Docker's 64 MB default makes Firefox's pages crash.

(D124) The image carries `pulseaudio` for the pages' sound: the server starts a private one inside the container
(its socket in `/data/pulse`) and nothing needs to be passed from the NAS. **An image built before D124 has no sound
and refuses downloads: rebuild it** (`docker build` again, then recreate the stack in Portainer). The private
pulseaudio path has not been run in Docker yet (no Docker on the PC where it was built): if the log says "sound: not
available", the pages still work, silent.

## Windows and macOS

Install Firefox, put the program somewhere, and start it (`zenith-render.exe` from a command window, or at login with
the Task Scheduler; on macOS a LaunchAgent or the Terminal). The firewall must let port 8119 in from the home network.

## On the Amiga

Zenith Web's Options, tab **Rendering**: type a name (any word, say `pc`), the server's address (its name or IP, and
`:PORT` when it is not 8119) and the token, then **Add**; **Test** shows the round trip. Choose **Listed sites** or
**Every site** at the top. Several servers can be listed: the quickest is used, or the list's order (a default and its
backups). The list is the file `~/.config/zenith-web/render-servers` (mode 600).

## Safety

- Keep port 8119 inside the home network: no port forwarding on the router. (D124) The link is encrypted with the
  token (ChaCha20-Poly1305; Zenith Web's setting `render-encrypt`): by default everything the Amiga sends, passwords
  too, the addresses, the files' names and the clipboard; the pages' pictures and sound and the files' bytes too on
  a fast Amiga (`auto`), not on a 68020/030 (encrypting them would cost it more than drawing them). An older server does not encrypt: the Amiga then
  refuses it (update the server) unless Encryption is Off. Whoever learns the token can read a recording of the link:
  keep its file private on both sides.
- The token is never sent: the Amiga proves it knows it (HMAC-SHA256 over a random number). Three wrong proofs from one
  address in a minute make it wait half a minute.
- Only http: and https: pages are opened (not `file:` or Firefox's own pages); a download is passed to the Amiga
  that asked for it (D124), an older viewer's refused.
- The server runs a full Firefox for the Amiga: keep Firefox updated (the system's updates; the Docker image rebuilt).

2026-12-20, D119.

2026-12-22, D124: sound, downloads, uploads, the encryption.
