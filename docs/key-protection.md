# Protecting the release key: a proposal to choose from

Audit 2026-12-24, finding SYS-03. Written for the partner; nothing here has been done to the real key.

## The problem, in plain words

Every installed Zenix accepts a new kernel and base system if it is signed with the release key. That key is one
small file on the everyday PC, readable by anything that runs as you: every program, and every autonomous session,
of which this project runs many. Whoever copies that file can sign a system update that every machine installs.
There was also no tested way to change the key afterwards.

## What is built now (tested with throwaway keys only)

- **A key can be changed and retired without touching the machines by hand** (DESIGN D21 amendment 1, "the key
  list"). The old key signs a short statement, "from now on trust these keys"; machines fetch it with the package
  list. Only the first key of a list may sign such a statement. `tools/host/keyrot-test.sh` tests it on the PC.
- **`tools/zsign.py` signs with a key that has a passphrase** (it asks on the terminal, once a run, and refuses
  when there is no terminal), and **refuses a key file that others can read**.
- **A limit to know:** only a zenixboot and a zpkg that contain this change understand key lists. The zenixboot on
  a card today (0.3b1) does not; it has to be copied by hand once (0.3b2), as any zenixboot change. So the right
  moment is before the first public release.

## The three choices

They are not exclusive: 1 is the base, 2 and 3 build on it.

### 1. A passphrase on the key file

The key file is stored encrypted; signing asks for the passphrase.

- **Protects against:** anything that only *reads* the file: a session that looks around, a stray copy, every
  backup of the home folder, the NAS, a stolen disk.
- **Does not protect against:** a program running as you that waits for the moment you type the passphrase (it can
  watch the signing program, or change `zsign.py` itself: sessions edit this repository). It makes theft hard and
  noisy, not impossible.
- **Costs per release:** typing the passphrase once per signing run. And the weekly re-signing of the package
  lists (D22 6.2 step 5, a timer) can no longer run by itself: either you start it (a minute), or it runs every
  two to four weeks instead (a list is good for 60 days).
- **If the passphrase is forgotten:** the key is lost. See "If a key is lost" below.
- **How (verified here with a test key, OpenSSL 4.1):**
  `openssl pkcs8 -topk8 -v2 aes-256-cbc -scrypt -in OLD.key -out NEW.key`, `chmod 600 NEW.key`, check that
  `zsign.py sign --key NEW.key` works, then delete OLD.key and every backup copy of it. Money: none.

### 2. A hardware token

The key lives inside a small USB device and cannot be copied out; the device signs, with a touch of its button.

- **Protects against:** copying the key, by anyone, ever. A program running as you can at most get one signature
  at the moment you touch the button, and only while the device is plugged in.
- **Does not protect against:** exactly that one signature: the device does not show what it signs.
- **What kind (from memory, not checked against today's products or prices):** a YubiKey 5 (about 600-800 kr) or
  a Nitrokey 3 (about 700-900 kr). Both can hold an Ed25519 key in their OpenPGP part; newer YubiKeys (firmware
  5.7 and later) also in their PIV part. Two devices are needed (one is the backup), or the backup is a key on
  paper, which is then the weak spot.
- **How signing would work (not built, not tried: there is no token on this PC):** Zenix's signature is a plain
  Ed25519 signature over 58 bytes. The device's OpenPGP part can make one when asked through the ssh-agent
  protocol (gpg-agent offers it), or its PIV part through PKCS#11 with OpenSSL. `zsign.py` would get one more way
  of signing, about a day's work including tests with a real device. The modern "FIDO" keys (`ed25519-sk`) do
  **not** fit: they sign their own wrapping around the data, which zenixboot cannot check.
- **Costs per release:** one touch per signed file. A release signs every changed package and the lists: dozens
  of touches, unless the device is set to remember a touch for 15 seconds. No unattended weekly re-signing.
- **If the device is lost or breaks:** the backup device; without one, the key is lost.

### 3. An offline root key that signs a working key

Two keys. The **root key** is the first in the list: it alone can change the list. It is used a few times a year
and otherwise lives on a USB stick (and on paper) in a drawer, with a passphrase. The **working key** stays on the
PC and signs the releases and the weekly lists.

- **Protects against:** a lasting disaster. If the working key is copied, you take the stick out, sign "trust this
  new working key instead", publish it, and every machine that fetches its package list drops the stolen key. No
  machine is visited. The root key is never on the PC while sessions run.
- **Does not protect against:** what the thief signs *until* you notice and retire the working key: a working key
  signs anything a release needs, a system update too. It limits how long, not how much.
- **Costs per release:** nothing extra (the working key is a file, as today; the weekly timer keeps running).
  A working-key change: ten minutes with the stick. Each change adds one signature check (6-9 seconds on a stock
  A1200, an estimate) to every later system update, and the list holds 16 changes: so change it when there is a
  reason, or once a year, not monthly.
- **If the working key is lost:** make a new one, the root key signs it in. **If the root key is lost:** see below.

## If a key is lost

A machine trusts up to four keys at once, and any of them can sign a release. So keep **a second key from the
start** (D21 6.3's "current and next"), made once and stored away from the PC: if the first is lost, the second
still signs releases, among them a new zpkg with new keys built in. What is then no longer possible is changing
the list (only the first key can), so zenixboot's keys change by hand, as before this work. If **every** key is
lost, each machine needs a new zenixboot and zpkg copied by hand.

## Recommendation

1. **Now, before anything public is signed: choice 1**, on a **new** key pair made with a passphrase from the
   first second (the present file, by its size, has no passphrase and every session could read it; nobody can say
   it was never copied), plus a second, spare key pair made the same day and kept on a USB stick and paper elsewhere.
   Both public halves go into `tools/keys/` (the everyday one as `zenix-release-1.pub`: the first one hands
   over). If machines other than yours already trust the present key, the present key signs a hand-over to the
   new ones instead; that is what the key list is for.
2. **Signing becomes a step you start** in a terminal (a release, and the re-signing every two to four weeks).
   No session signs.
3. **Later, if typing the passphrase is a nuisance: choice 2** (a touch instead of a passphrase, and the key
   cannot be copied at all). **Choice 3 only if unattended weekly re-signing is wanted back**, knowing that the
   working key on the PC is then as exposed as the key is today, only replaceable.

## A key change, step by step (as tested with test keys)

1. `tools/zsign.py handover --key OLD.key keys.list OLD.pub NEW.pub`: both trusted, OLD still hands over.
2. `tools/mkrepo.py keys REPO CHANNEL keys.list`, then `mkrepo.py resign REPO CHANNEL`, publish. Machines take
   the list at their next `zpkg -Sy`.
3. Sign a release with NEW and see it install on your own machine.
4. Only then, to retire OLD: `zsign.py handover --key OLD.key keys.list NEW.pub`, publish as in 2. Pool files
   that OLD signed must be signed again first (`mkrepo.py check` names them).
5. `tools/zsign.py keys keys.list --pub OLD.pub` shows the list and checks it as a machine would.

## What was verified, and what was not

- **Verified on the PC (2026-12-24, test keys):** the hand-over and every refusal in `tools/host/keyrot-test.sh`
  (115 checks passed, in a plain build: the PC was too busy that day for the build with the memory checkers, which
  is still to be run); signing with a passphrase-protected key; the refusal of a readable key file; `mkrepo.py
  keys` and `check` (9 checks in `tools/host/zpkg-test.sh`, the same plain build).
- **Not verified:** a real update across a key change in FS-UAE or on an Amiga (the test for zpkg is written,
  `tools/zpkg-emu-test.sh k`, and has never run; there is none yet for zenixboot); anything about hardware tokens
  (no device here; prices and firmware numbers are from memory).
