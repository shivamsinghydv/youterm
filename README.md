# YouTerm

## Getting Started

### 1. Install dependencies (Debian / Ubuntu)

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libncurses-dev mpv
pip install -U yt-dlp
curl -fsSL https://deno.land/install.sh | sh
```

### 2. Build

```bash
cd music-player
cmake -B build -S .
cmake --build build -j$(nproc)
```

### 3. Check your setup

```bash
./build/ytmp --preflight
```

### 4. Add a playlist

Run `./build/ytmp` once to create `~/.config/ytmp/config.toml`, then add:

```toml
[[playlists]]
name = "My Playlist"
url = "https://www.youtube.com/playlist?list=YOUR_PLAYLIST_ID"
```

### 5. Run

```bash
./build/ytmp
```
# Software Architecture

`YouTerm` is a terminal music player for YouTube playlists. It is built from small, independent parts, so any one of them can be replaced without touching the others.

![ytmp block diagram](docs/architecture.png)

## How it works

1. **Playlists:** `ytmp` fetches your playlists in the background. Cached playlists load instantly on launch.
2. **Download:** The next track is downloaded ahead of time, so playback stays smooth.
3. **Playback:** `mpv` plays the audio. `ytmp` only controls it.
4. **Interface:** The terminal UI stays responsive while all of this happens.

## Requirements

Install these before running `ytmp`. A startup check tells you if any are missing.

- `yt-dlp`
- `mpv`
- `deno`

## Configuration

Settings live in `~/.config/ytmp/config.toml`.

If you use a `cookies_file` for private or unlisted playlists:

- Run `chmod 600` on it. `ytmp` warns you if other users can read it.
- Cookies are used only when needed. They are never shown in logs.
