# Disk on the network (NBD)

A Hub has 10 MB of flash for its data and no room to spare. With a disk on the network, some of the
larger files that the Hub only reads, and the downloads of an update, go to a server in the home
network. The Hub needs Linux 6.18 (`docs/KERNEL_PACKAGES.md`, package `nbd`; a Hub Pro 2400 has it in
its root file system). It is set up in the web app, **Settings**, **Network disk**, or with the API.

## 1. What goes there

| File | On the disk | Without the server |
| --- | --- | --- |
| Themes (`/cache/www/assets/themes/*`) | `www/assets/themes/` | the theme list is empty; the web app itself works |
| Screen preview (`remote_render.wasm.gz`) | `www/assets/` | no preview |
| Icon archive (`/cache/icons.tar.gz`), if the Hub has one | `icons.tar.gz` | no icons to pick from |
| Uploaded icons and the icons in use (`/data/harmony/custom_icons`, `stock_icons`) | `custom_icons/`, `stock_icons/` | the web app shows no image; a remote keeps the icons it has |
| Plugin programs (`/data/harmony/plugins/<id>`) | `plugins/<id>/` | the plugins stand still |
| Downloads of an update, only on a Hub with 32 MB RAM | `ota/`, emptied after the update | in RAM, as without a disk |

The web app's scripts, the Hub's own programs and all settings stay on flash, and so does what a
plugin stores (`/data/harmony/plugin-data`: pairings, keys): **the Hub starts and works without the
server**, except for its plugins. Nothing secret is written to the disk.

## 2. Setting it up

The server exports a plain disk or file, one for each Hub, with the standard NBD protocol. Any NBD
server that accepts a second connection while the first one is open will do. This sets up
`nbd-server` in Docker on a Linux host, for two Hubs. The folder and the export names are examples:

1. Make a folder with one empty image for each Hub. `truncate` makes a sparse file, which takes room
   on the host only as data is written:

   ```bash
   sudo mkdir -p /opt/harmony-nbd && cd /opt/harmony-nbd
   for hub in hub1 hub2; do [ -f "$hub.img" ] || sudo truncate -s 2G "$hub.img"; done
   ```

2. Save these three files in it. `nbd-server.conf`, one section for each export:

   ```ini
   [generic]
       user = root
       group = root
       port = 10809
       allowlist = true

   [hub1]
       exportname = /data/hub1.img
       flush = true
       fua = true

   [hub2]
       exportname = /data/hub2.img
       flush = true
       fua = true
   ```

   `Dockerfile`:

   ```dockerfile
   FROM alpine:latest
   RUN apk add --no-cache nbd
   CMD ["nbd-server", "-n", "-C", "/etc/nbd-server/config"]
   ```

   `docker-compose.yml`:

   ```yaml
   services:
     harmony-nbd:
       build: .
       container_name: harmony-nbd
       restart: unless-stopped
       ports:
         - "10809:10809"
       volumes:
         - /opt/harmony-nbd:/data
         - /opt/harmony-nbd/nbd-server.conf:/etc/nbd-server/config:ro
   ```

3. Start it and look at its state, which must be `running` with 0 restarts:

   ```bash
   sudo docker compose up -d --build
   sudo docker inspect --format '{{.State.Status}} {{.RestartCount}}' harmony-nbd
   ```

4. In the web app, open **Settings**, **Network disk**, and enter the host's address, port 10809 and the
   export's name (`hub1`).

Without Docker, install the `nbd-server` package (`nbd` on Alpine and Fedora) and use the same
configuration with the real paths of the images.

- **`-n`, not `-d`**, in a container. With `-d` the server takes one connection at a time and ends with
  it: a Hub could not connect again after an outage.
- To add a Hub, make its image and its section, then `sudo docker restart harmony-nbd`. Connected Hubs
  come back by themselves.
- Docker opens a published port past the rules of UFW. To let only the Hubs in, filter in Docker's
  `DOCKER-USER` chain or on the router.
- 1 GB is plenty. Of a disk over 16 GB the first 16 GB are used.
- **Plain NBD has no login and no encryption.** Use it only in a trusted home network, and never open
  its port to the internet. Who can reach the server can read and change these files. Programs and
  the root file system of an update are therefore checked against the signed release manifest again
  after they were copied from the disk to flash. **Plugins run from the disk**: who can change them
  there runs programs on the Hub.
- One export serves one Hub. Two Hubs on one export would destroy its file system.

`POST /api/net-disk` with `{"action": "setup", "host": "...", "port": 10809, "export": "hub1"}` installs
the package, connects, formats an **empty** disk with ext4 and moves the files. A disk that holds
anything else is refused (state `not-ours`) until the request says `"erase": true`. `{"action": "off"}`
brings the files back to flash and disconnects. Uploaded icons, the icons in use and plugins all come back, or
the disk stays in use and `message` says how much room is missing (1 MB stays free). Themes and the icon
archive come back as far as they fit; the next update or deploy installs them again. Without the server
nothing can come back: icons and plugins are missing until the same disk is set up again. While a disk is in
use, another one is refused: turn the first off. During an update both actions are refused. `GET
/api/net-disk` shows the state. See [API.md](API.md).

## 3. How it works

`payload/scripts/net_disk.sh` does all of it; `init.sh` starts it when `/data/harmony/net_disk.conf`
exists, `safe_reboot.sh` stops it.

- **Its own disk.** The ext4 UUID is made from the Hub's unit id. A Hub mounts and uses only a disk
  with its own UUID, so a wrong export name never costs data, and a Hub after a factory reset finds
  its disk again. An empty disk is one whose first MB is zero.
- **The link.** The disk is mounted on `/tmp/netdisk.mnt`, and every reader goes through the link
  `/tmp/netdisk`. `nbd_client` removes the link when the server is lost and sets it again when it is
  back. Without it a reader finds no file, instead of waiting for the network.
- **Icons and plugins leave a link** on flash, `custom_icons/x.png` to `/tmp/netdisk/custom_icons/x.png`.
  So the Hub knows what it has while the disk is away: `hub_rf` sends the remotes the same
  configuration, without taking another image in its place, and the plugin list says that the files are
  away. Deleting one on the Hub removes the link; the file goes at the next look. Set up again after a
  factory reset, the disk gives the uploaded icons back.
- **Plugins** move one at a time and stand still for a few seconds. `hub_daemon` stops those on the disk
  when the link goes and starts them within 10 seconds after it is back. An install or update writes
  to flash first, so it needs the room there, and the plugin moves at the next look.
- **A lost server.** The kernel gives an answer 15 seconds, then holds reads for 15 more for a new
  connection. Only a read that was already running waits, 30 seconds at most, and then fails; the web
  app's other requests go on. While `hub_rf` sends an icon to a remote, that can hold its
  other work. `net_disk.sh` looks every 30 seconds, and mounts the disk again after a file system check
  (`e2fsck`). A shorter outage is often not noticed: what is in use is in RAM, and plugins run on.
- **New files.** An update or `build/deploy_hub.py` can write these files to flash, for example while
  the server is away. They are moved at the next look.
- Mounted `noatime,nosuid,nodev,errors=remount-ro`.

Measured on two Hubs: over Wi-Fi about 0.7 to 0.9 MB/s reading and 2 MB/s writing, over a 100 Mbit/s
USB Ethernet adapter 5 to 6.9 and 3.5 to 4.8 MB/s. The modules and the mount take about 1.2 MB of RAM.

## 4. What it saves

Themes and preview take about 1.6 MB of flash unpacked, the icon archive another 1.6 MB when it is
installed. The package itself needs about 1 MB, except on a Hub Pro 2400, which has it in the root
partition.
