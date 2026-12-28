# Streamzetje

A small Winamp plugin that gives internet radio streams a nudge when they get stuck.
("Zetje" is Dutch for a little push.)

*Nederlandse uitleg staat onderaan.*

## Why

In Winamp 5.9.1, the first `https://` stream after starting Winamp can hang on
`[Connecting to host]`. Starting it a second time works. Streams can also stall or
drop after a few hours. Streamzetje presses stop and play for you.

## What it does

| Situation | Action |
|---|---|
| First https stream of the session hangs | restart after 4 seconds |
| Any other stream hangs while connecting | restart after 8 seconds |
| The time counter freezes during playback | restart after 10 seconds |
| The connection drops | restart the same station after 2 seconds |
| It keeps failing | retry with longer pauses, up to about a minute |

It leaves stop, pause, local files and podcasts alone. A station that has never
played is tried 5 times.

It does not detect silence while the counter keeps running.

## Install

1. Close Winamp.
2. Download `gen_streamzetje.dll` from the Releases page and put it in Winamp's
   `Plugins` folder, usually `C:\Program Files (x86)\Winamp\Plugins`.
3. Start Winamp. The plugin is listed under Preferences > Plug-ins > General Purpose.

To remove it, close Winamp and delete the file.

The settings file `gen_streamzetje.ini` and the log `gen_streamzetje.log` are usually in
`%APPDATA%\Winamp\Plugins`. Messages and settings are in Dutch.

## Status

The https start problem has been tested in Winamp 5.9.1. The other situations have only
been tested in a simulation so far. The plugin is built to run on Windows XP as well, but
that has not been tested.

## Build

Run `./build.sh` with MinGW-w64 installed. No Winamp SDK needed.

## How it was made

The code was written by Claude (Anthropic's AI), based on ideas, diagnosis and testing in
Winamp by [zaadstra](https://github.com/zaadstra).
[dsp_restless](https://github.com/hartwork/dsp_restless) is an older plugin with a similar goal.

---

## Nederlands

Streamzetje start een internetstream in Winamp opnieuw als hij blijft hangen op
`[Connecting to host]`, stilvalt of de verbinding verliest. Bij stop, pauze, mp3's en
podcasts doet hij niets.

**Installeren:** sluit Winamp, zet `gen_streamzetje.dll` (zie Releases) in de map `Plugins`
van Winamp en start Winamp weer.

**Instellingen:** Ctrl+P > Plug-ins > General Purpose > dubbelklik op Streamzetje.
