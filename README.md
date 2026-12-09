# Dive Journal: libdivecomputer e ponte nativo

Questo repository contiene il sorgente della libreria nativa `libdive_native.so` dell'app Android **Dive Journal**: la usa per scaricare le immersioni dai computer subacquei.

La libreria è composta da:

- **[libdivecomputer](https://github.com/libdivecomputer/libdivecomputer)**, al commit `9e6c3c8328562b9b82abce7b476d86e79046d446`, **senza modifiche**. Non è copiata qui: `CMakeLists.txt` la scarica dal repository ufficiale al momento della compilazione. libdivecomputer è scritta da Jef Driesen e dai suoi collaboratori (https://www.libdivecomputer.org).
- il **ponte** (`bridge/`): poche funzioni C che collegano libdivecomputer al Bluetooth LE di Android e all'app. Sono scritte per Dive Journal.

Le due parti sono distribuite con la licenza **GNU Lesser General Public License 2.1** o, a scelta, una versione successiva. Il testo completo è nel file [`COPYING`](COPYING).

Questo software è distribuito nella speranza che sia utile, ma SENZA ALCUNA GARANZIA, come previsto dalla GNU LGPL 2.1 (vedi `COPYING`).

Il resto dell'app (interfaccia, database, Convalida, server) non fa parte di questa libreria. Chiama la libreria solo attraverso le funzioni dichiarate in `bridge/*.h`.

## Cosa contiene

| File | Cosa è |
|---|---|
| `CMakeLists.txt` | Compilazione: scarica libdivecomputer al commit indicato e la compila insieme al ponte. È identico a quello usato nell'app (`android/app/src/main/cpp/CMakeLists.txt`). |
| `bridge/ble_iostream.c/.h` | Canale Bluetooth LE personalizzato di libdivecomputer (`dc_custom_open`): i byte passano dall'app, che usa il Bluetooth di Android. |
| `bridge/dive_bridge.c/.h` | Apertura del computer, scarico delle immersioni, diario tecnico, annullamento. |
| `bridge/dive_descriptor.c/.h` | Riconoscimento di marca e modello dal nome Bluetooth. |
| `bridge/dive_parser_bridge.c/.h` | Lettura di un'immersione già scaricata (profilo, miscele, eventi). |
| `COPYING` | Testo della GNU LGPL 2.1. |

## Come ricompilare la libreria

Servono l'**Android NDK 28.2.13676358** e **CMake 3.22.1** con Ninja (si installano dall'SDK Manager di Android Studio), più `git`.

```sh
# per i telefoni a 64 bit (arm64-v8a); per i 32 bit usare ANDROID_ABI=armeabi-v7a
cmake -S . -B build/arm64-v8a -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/arm64-v8a
```

Il risultato è `build/arm64-v8a/libdive_native.so`.

Per usare una versione modificata di libdivecomputer basta cambiare `GIT_REPOSITORY` e `GIT_TAG` in `CMakeLists.txt`, oppure puntare a una copia locale con `-DFETCHCONTENT_SOURCE_DIR_LIBDIVECOMPUTER=/percorso/libdivecomputer`. Le funzioni dichiarate in `bridge/*.h` devono restare le stesse: l'app chiama quelle.

## Come sostituire la libreria nell'app

L'APK di Dive Journal contiene la libreria come file separato, in `lib/arm64-v8a/libdive_native.so` e `lib/armeabi-v7a/libdive_native.so`. Per provare una versione modificata:

1. estrarre l'APK installato (per esempio con `adb shell pm path` e `adb pull`) o quello scaricato;
2. sostituire `libdive_native.so` nella cartella del proprio processore;
3. riallineare e firmare l'APK con una propria chiave (`zipalign`, poi `apksigner sign`);
4. installarlo con `adb install`.

Attenzione: l'APK firmato con un'altra chiave **non si installa sopra** quello di Google Play. Prima va disinstallata l'app, e con lei si cancellano i dati sul telefono. Per non perderli fare prima "Esporta copia del logbook" dall'app.

## Dove trovare la versione usata da ogni release

Ogni versione dell'app pubblicata su Google Play corrisponde a un tag di questo repository con lo stesso numero, per esempio `v1.0.0`.

## Contatto

Per domande sul sorgente: supporto@divejournal.app

---

## English summary

Source code of `libdive_native.so`, the native library of the Dive Journal Android app: the unmodified [libdivecomputer](https://github.com/libdivecomputer/libdivecomputer) at commit `9e6c3c8328562b9b82abce7b476d86e79046d446`, fetched at build time, plus a small bridge (`bridge/`) linking it to Android Bluetooth LE. Both are licensed under the GNU LGPL 2.1 or later (see `COPYING`). Build with Android NDK 28.2.13676358 and CMake 3.22.1 using the commands above. The library is a separate file inside the APK and can be replaced with a modified build: replace it, then re-sign the APK. libdivecomputer is written by Jef Driesen and its contributors (https://www.libdivecomputer.org). This software is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY, as provided by the GNU LGPL 2.1 (see `COPYING`). Questions about the source: supporto@divejournal.app
