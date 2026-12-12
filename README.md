# ScoreConductor

Turn a group of phones into a carol choir. A LilyGo T-Display-S3 runs its own Wi-Fi network and conducts the music. Each phone joins, picks one or more parts (Soprano, Alto, Tenor, Bass) and plays them through its speaker. Up to 10 phones can join at once. There is no app to install, and no internet connection is needed.

## Using it

### On the board

The screen labels sit next to the two buttons.

| Button | Press | Action |
| --- | --- | --- |
| PLAY / STOP | Short | Start the current carol from the beginning, or stop it |
| NEXT SONG | Short | Go to the next carol. If one is playing, the next starts straight away |
| NEXT SONG | Hold | Switch between the two QR codes |

A carol repeats until you stop it or move on. The screen also shows the number of connected phones and the battery level.

### On each phone

1. Scan the blue QR code to join the Wi-Fi network. If the phone warns that there is no internet, stay connected.
2. The board switches to the red QR code for 20 seconds when a phone joins. Scan it to open the page. If you miss it, hold NEXT SONG to switch codes. You can also type `http://192.168.4.1` into the browser.
3. Tap **Tap to Enable Audio** and turn the volume up.
4. Choose one or more parts. You can change them while a carol is playing.

The page tries to keep the phone awake. For a performance, it is safer to turn the phone's auto-lock off as well (iPhone: Settings > Display & Brightness > Auto-Lock > Never, with Low Power Mode off).

## Building it

### What you need

- A LilyGo T-Display-S3. A LiPo battery is optional.
- Windows with [Arduino IDE 2](https://www.arduino.cc/en/software). `build.ps1` uses the command-line tool that comes with it.
- The **esp32** boards package by Espressif, from the IDE's Boards Manager.
- These libraries:

| Library | Tested version |
| --- | --- |
| [ESP Async WebServer](https://github.com/ESP32Async/ESPAsyncWebServer) | 3.12.1 |
| [Async TCP](https://github.com/ESP32Async/AsyncTCP) | 3.6.1 |
| [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) | 2.5.43 |

**Set up TFT_eSPI for this board.** In the library's `User_Setup_Select.h`, comment out `#include <User_Setup.h>` and uncomment:

```cpp
#include <User_Setups/Setup206_LilyGo_T_Display_S3.h>
```

Updating the library can undo this.

### Set the Wi-Fi name and password

Edit these near the top of `ScoreConductor.ino`:

```cpp
const char* ssid = "Christmas Songs";
const char* password = "...";
```

The password must be **at least 8 characters**, or the network will not start. The QR code updates itself.

### Compile and upload

Connect the board by USB, open PowerShell in this folder and run:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Upload
```

| Option | Action |
| --- | --- |
| *(none)* | Compile only |
| `-Upload` | Compile and upload. The port is found automatically |
| `-Monitor` | Show serial output (Ctrl+C to exit). Add `-Upload` to build and upload first |
| `-Port COM5` | Use a specific port, if several boards are connected |
| `-ListPorts` | List the connected boards |
| `-Jobs 1 -Detailed` | Compile one file at a time and show every command |

The first build takes several minutes; later ones are faster.

You can also open `ScoreConductor.ino` in the Arduino IDE, select the board **LilyGo T-Display-S3** and click Upload.

## Adding carols

You need Python 3.9 or later and the `mido` package:

```powershell
pip install mido
```

1. Put the `.mid` file in the `midi` folder.
2. Run the converter:

   ```powershell
   python midiconvert.py
   ```

3. Compile and upload.

The converter turns every MIDI file into a `carol_<name>.h` file and rewrites `carols.h`, which is the playlist. Carols play in alphabetical order of file name.

**Titles** come from the file name. To set your own, convert that file by name; the title is kept on later runs. Up to 25 characters fit on the screen, and titles of 12 or fewer are shown larger.

```powershell
python midiconvert.py oh-little-town-of-bethlehem.mid --title "O Little Town"
```

**Parts:** a file with exactly four tracks containing notes is used as Soprano, Alto, Tenor and Bass, in that order. Anything else is split into four parts by pitch. This works best for hymn-style music with four voices, so listen to the result, especially for piano arrangements.

**To remove a carol,** delete both `midi/<name>.mid` and `carol_<name>.h`, then run the converter again.

## Releases

Ready-built binaries are on the [releases page](https://github.com/rockcat/ScoreConductor/releases). To install one without compiling, write the `.bin` file to address `0x0`, for example with Espressif's [web flasher](https://espressif.github.io/esptool-js/) in Chrome or Edge.

The version number is in `version.h`. It is shown on the screen next to the battery level and at the bottom of the phone page. To publish a new version:

1. Change the number in `version.h`, then commit, merge into `main` and push.
2. Run the release script. It needs the [GitHub CLI](https://cli.github.com), signed in.

```powershell
powershell -ExecutionPolicy Bypass -File .\release.ps1 -Notes "What changed"
```

Add `-DryRun` to check and compile without publishing.

## Troubleshooting

| Problem | Try |
| --- | --- |
| Phones cannot find or join the network | Check that the Wi-Fi password has at least 8 characters |
| No sound | Tap the audio button until it is green, turn the volume up, turn off silent mode, and check that a part is selected |
| The button says **Tap to Resume Audio** | The phone paused the sound, usually by going to sleep. Tap the button |
| Phones are slightly out of time with each other | Phones match their clocks to the board every 10 seconds, so allow a few seconds after opening the page. Bluetooth speakers add their own delay, so use the phone speaker. Keep the phones near the board |
| The screen is blank or garbled | Check the TFT_eSPI setup above |
| `build.ps1` "is not digitally signed" | Use the full `powershell -ExecutionPolicy Bypass` command above |
| The build stops making progress | Press Ctrl+C and try `-Jobs 1 -Detailed`. If the project is on a synced drive such as Google Drive, move it to a local folder |
| `QRCode` or `ECC_LOW` "was not declared" | Keep `qrcode.h` and `qrcode.c` in this folder. The ESP32 package has a different file with the same name |

## Files

| File | Purpose |
| --- | --- |
| `ScoreConductor.ino` | Main program |
| `web_page.h` | The phone web page |
| `version.h` | Version number |
| `midi/` | Source MIDI files |
| `midiconvert.py` | Converts MIDI files into carols |
| `carol_*.h`, `carols.h` | Converted carols and the playlist. `carols.h` is overwritten by the converter |
| `score_types.h` | Data types shared by the carols |
| `battery.h` | Battery level |
| `connectivity_checks.h` | Stops phones opening a sign-in window when they join |
| `nosleep_video.h` | Tiny video that helps keep phones awake |
| `qrcode.h`, `qrcode.c` | QR code library |
| `build.ps1` | Compiles and uploads |
| `release.ps1` | Publishes a release on GitHub |

## Credits

- QR codes: [QRCode](https://github.com/ricmoo/qrcode/) by Richard Moore (MIT licence)
- Keep-awake video: [NoSleep.js](https://github.com/richtr/NoSleep.js) by Rich Tibbett (MIT licence)
