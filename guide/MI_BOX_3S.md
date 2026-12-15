# Xiaomi Mi Box 3S (MDZ-19-AA) in italiano via ADB

**Dispositivo**: Xiaomi Mi Box 3S, mercato cinese, 2016 (CMIIT 2016AP3866). Amlogic S905X-H, 2 GB RAM, Android 6 con PatchWall, Wi-Fi ac, Bluetooth 4.1, USB 2.0, telecomando IR.
Fonti: [CNX Software](https://www.cnx-software.com/2016/11/17/xiaomi-introduces-mi-box-3c-and-3s-tv-boxes-with-artificial-intelligence-capabilities/), [zhushifu](https://www.zhushifu.cn/mdz-19-aa.html).

**Scelta**: lingua italiana via ADB, senza flash del firmware (reversibile con un ripristino di fabbrica).

## 1. Sul box: attiva ADB
Menu cinesi, fonte [smzdm](https://post.smzdm.com/p/a27npmn7/):
- 设置 → 关于 → premi più volte su 产品型号 (modello) finché si attivano le opzioni sviluppatore.
- 电视设置 → 账号与安全 → ADB调试 → 允许.
- Annota l'IP: 电视设置 → 关于 → 网络信息 → IPV4地址. Mac e box sulla stessa rete.

## 2. Sul Mac: installa ADB e collegati
```
brew install android-platform-tools
adb connect IP_DEL_BOX:5555
```
Sul televisore scegli 永久允许 (consenti sempre). `adb devices` deve mostrare il box come `device`.

## 3. Android in italiano (tre tentativi)
a) Selettore di lingua di sistema:
```
adb shell am start -a android.settings.LOCALE_SETTINGS
```
Che l'italiano sia nell'elenco è [da verificare] ([CNX Software, Mi Box 3](https://www.cnx-software.com/2016/04/12/how-to-change-language-to-english-and-install-apps-remotely-on-xiaomi-mi-box-3-enhanced/)).

b) App "ADB Change Language" installata con `adb install`, poi:
```
adb shell pm grant net.sanapeli.adbchangelanguage android.permission.CHANGE_CONFIGURATION
```
[da verificare] su questa ROM.

c) Se nessuna funziona, la ROM non contiene l'italiano: resta solo il flash, sconsigliato (Xiaomi non lo supporta).

## 4. Launcher in italiano (facoltativo)
PatchWall resta in cinese. Si può installare un launcher compatibile con Android 6 con `adb install`. **Non disinstallare `com.mitv.tvhome`** prima di averne uno funzionante.

## Stato
In attesa di attivare ADB sul box e verificare `adb devices`.
