# Disk on the network (NBD)

A Hub has 10 MB of flash for its data and no room to spare. With a disk on the network, some of the
larger files that the Hub only reads, and the downloads of an update, go to a server in the home
network. The Hub needs Linux 6.18 (`docs/KERNEL_PACKAGES.md`, package `nbd`; a Hub Pro 2400 has it in
its root file system). Settings in the web app do not exist yet: set it up with the API.

## 1. What goes there

| File | On the disk | Without the server |
| --- | --- | --- |
| Themes (`/cache/www/assets/themes/*`) | `www/assets/themes/` | the theme list is empty; the web app itself works |
| Screen preview (`remote_render.wasm.gz`) | `www/assets/` | no preview |
| Icon archive (`/cache/icons.tar.gz`), if the Hub has one | `icons.tar.gz` | no icons to pick from; the icons in use are kept in `/data/harmony/stock_icons` |
| Downloads of an update, only on a Hub with 32 MB RAM | `ota/`, emptied after the update | in RAM, as without a disk |

The web app's scripts, the programs, the plugins and all settings stay on flash: **the Hub starts and
works without the server**. Nothing secret is written to the disk.

An icon taken into use is kept on flash from the next start of `hub_daemon` on.

## 2. Setting it up

The server exports a plain disk or file, one for each Hub, with the standard NBD protocol. With
`nbd-server`:

```
# /etc/nbd-server/config
[hub1]
exportname = /srv/nbd/hub1.img
```

- Start it with `-n` in a container, so that it accepts several connections.
- 1 GB is plenty. Of a disk over 16 GB the first 16 GB are used.
- **Plain NBD has no login and no encryption.** Use it only in a trusted home network, and never open
  its port to the internet. Who can reach the server can read and change these files. Programs and
  the root file system of an update are therefore checked against the signed release manifest again
  after they were copied from the disk to flash.
- One export serves one Hub. Two Hubs on one export would destroy its file system.

`POST /api/net-disk` with `{"action": "setup", "host": "...", "port": 10809, "export": "hub1"}` installs
the package, connects, formats an **empty** disk with ext4 and moves the files. A disk that holds
anything else is refused (state `not-ours`) until the request says `"erase": true`. `{"action": "off"}`
brings the files back to flash and disconnects; a file that would leave less than 1 MB free is not
brought back (the next update or deploy installs it again). `GET /api/net-disk` shows the state. See
[API.md](API.md).

## 3. How it works

`payload/scripts/net_disk.sh` does all of it; `init.sh` starts it when `/data/harmony/net_disk.conf`
exists, `safe_reboot.sh` stops it.

- **Its own disk.** The ext4 UUID is made from the Hub's unit id. A Hub mounts and uses only a disk
  with its own UUID, so a wrong export name never costs data, and a Hub after a factory reset finds
  its disk again. An empty disk is one whose first MB is zero.
- **The link.** The disk is mounted on `/tmp/netdisk.mnt`, and every reader goes through the link
  `/tmp/netdisk`. `nbd_client` removes the link when the server is lost and sets it again when it is
  back. Without it a reader finds no file, instead of waiting for the network.
- **A lost server.** The kernel gives an answer 15 seconds, then holds reads for 15 more for a new
  connection. Only a read that was already running waits, 30 seconds at most, and then fails; the web
  app's other requests go on. `net_disk.sh` looks every 30 seconds, and mounts the disk again after
  a file system check (`e2fsck`).
- **New files.** An update or `build/deploy_hub.py` can write these files to flash, for example while
  the server is away. They are moved at the next look.
- Mounted `noatime,nosuid,nodev,noexec,errors=remount-ro`.

Measured on two Hubs: over Wi-Fi about 0.7 to 0.9 MB/s reading and 2 MB/s writing, over a 100 Mbit/s
USB Ethernet adapter 5 to 6.9 and 3.5 to 4.8 MB/s. The modules and the mount take about 1.2 MB of RAM.

## 4. What it saves

Themes and preview take about 1.6 MB of flash unpacked, the icon archive another 1.6 MB when it is
installed. The package itself needs about 1 MB, except on a Hub Pro 2400, which has it in the root
partition.
