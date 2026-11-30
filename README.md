# onkyo-lpf10m01-nes

ONKYO のデジタルフォトフレーム **LPF10M01**(SoC は Terawins T373AT、Linux 2.6.14・MIPS32)で、NES(ファミコン)のゲームを動かす SD カードです。
本体のファームウェアには手を加えません。SD カードを挿して電源を入れると、写真の画面の数秒後にゲームを選ぶ画面が出ます。

An SD card that runs NES homebrew games on the ONKYO LPF10M01 digital photo frame (Terawins T373AT, Linux 2.6.14, MIPS32), without modifying the frame's firmware. Japanese documentation below.

| ゲームを選ぶ画面 | 240p Test Suite |
|---|---|
| ![選ぶ画面](docs/screenshots/menu.png) | ![240pee](docs/screenshots/game_240pee.png) |
| **Boing Ball** | **Concentration Room** |
| ![boing](docs/screenshots/game_boing.png) | ![croom](docs/screenshots/game_croom.png) |
| **Thwaite** | |
| ![thwaite](docs/screenshots/game_thwaite.png) | |

写真は、フォトフレームと同じエミュレーターの中身(`t373/` の `nes_t373.c`・`nes_ppu_t373.c` など)を Mac で動かして撮った物です(`host/`)。選ぶ画面は `t373/menu_t373.c` の描く関数をそのまま Mac で呼び、フォトフレームの画面のメモリと同じ 1024×600 の形で描いています。ゲームの画面は、フォトフレームと同じく、真ん中の 768×600 に横 3 倍・縦 2.5 倍で描いた形にしてあります。

## 使い方

1. [Releases](../../releases) の `onkyo_nes_sd.img.zip` を展開し、`onkyo_nes_sd.img`(128 MiB)を SD カードに書く(balenaEtcher、`dd` など)。
2. カードをフォトフレームに挿して電源を入れる。写真の画面が出てから数秒で「SELECT GAME」が出る。
3. 上下で選び、決定(本体)か A・START で始める。最後の「BACK TO PHOTOS」で写真の画面に戻る。

| 操作 | 本体のボタン | USB のコントローラー |
|---|---|---|
| 上下左右 | 上・下・左・右のカーソル | 十字キー・左スティック |
| A / B | 決定 / 戻る | A / B |
| START | メニューを短く押す | START |
| SELECT | ― | BACK |
| ゲームを終えて選ぶ画面に戻る | メニューを 2 秒押し続ける | SELECT(BACK)と START を一緒に 1 秒押し続ける |
| 色の出し方を替える | ― | Y |

- 音は本体のスピーカーから出ます。
- 画面は 1 秒 30 コマで描きます(計算は 1 秒 60 コマ)。CPU の使用率を約 70% に抑えるためです。
- 1 コマおきに出し分けて点滅させているスプライト(マリオブラザーズのカニなど)は、描かないコマの分も空いた画素に重ねて描くので、1 秒 30 コマでも両方見えます。
- 色は FCEUX の既定の色の表を使います。コントローラーの Y を押すたびに、液晶への色の出し方を 5 通りで切り替えます(左下の白い四角の数が番号。ゲームを始めるたびに 1 に戻ります。番号ごとの中身は下の表)。
- ゲームを足すときは、カードの `nes/` に `.nes` のファイルを置くだけです。名前の順に並びます(名前は 255 バイトまで、2000 本まで)。画面に出せる文字は英数字と記号だけです。
- 自動で動かしたくないときは、カードの `nes/autorun` を消します。

| Y の番号 | 明るさの範囲 | 色の濃さ |
|---|---|---|
| 1(標準) | 16〜235 | 青み 1.2 倍・赤み 1.8 倍 |
| 2 | 0〜255 | 1.5 倍 |
| 3 | 1〜254 | 1.5 倍 |
| 4 | 16〜255 | 1.5 倍 |
| 5 | 16〜235 | 1.5 倍 |

### USB のコントローラー

- 本体のホスト側の USB の口(USB メモリー用)に挿すと、1 秒ほどで使えます。抜いて挿し直しても使えます。
- 使えるのは Xbox と同じ方式(XInput)のコントローラーです。確かめたのはロジクール F310(裏のスイッチを X にする)です。
- ファン付きのロジクール Chillstream は、ファンを回すと 1 分ほどで効かなくなりました(ファンを止めれば使えます)。
- 本体の USB の口は 2 つありますが、ホスト(コントローラー)と PC 用は同時に使えません。コントローラーを挿したまま PC と繋ぐと、PC 側からカードが見えなくなり、電源の入れ直しが要ります。

## 入っているゲーム

どれも作者が自由に配ることを認めている自作のゲーム(ホームブリュー)です。市販のゲームは入っていません。

| ゲーム | 作者 | 決まり | 元 |
|---|---|---|---|
| 240p Test Suite | Damian Yerrick ほか | GPL-2.0 | https://github.com/pinobatch/240p-test-mini |
| Boing Ball | Brad Smith (rainwarrior) | CC BY 4.0 | https://github.com/bbbradsmith/boingnes |
| Concentration Room | Damian Yerrick | GPL-3.0 | https://github.com/pinobatch/croom-nes |
| Thwaite | Damian Yerrick | GPL-3.0 | https://github.com/pinobatch/thwaite-nes |

## 作った経緯

2026 年 11 月、再起動を繰り返すようになった LPF10M01 を、NAND を読み出して直しました(その経緯と道具は [onkyo-lpf10m01-rescue](https://github.com/tkdesign-jp/onkyo-lpf10m01-rescue))。直す途中で、SD カードの `autoexec.sh` が起動のたびに root で動くこと、ユーザーのプログラムから SoC のレジスタと画面のメモリに直接届くことが分かりました。そこで「この上でゲームを動かせないか」と試したのが、このカードです。

1. **libc なしで動かす**: 本体の Linux は 2.6.14・uClibc で、musl で静的に組んだプログラムは起動の直後に落ちました(`set_thread_area` が無いため、と見ています)。そこで標準のライブラリの代わりを自分で書き(`t373/nlibc.c`。システムコールを直接呼ぶ)、NES のエミュレーター nofrendo([nofrendo_nesemu_linux](https://github.com/18650official/nofrendo_nesemu_linux))を移しました。浮動小数点の回路が無いので、音と走査線の計算を整数に直しています。
2. **画面**: 写真のアプリ(`last_app`)を `kill -STOP` で止め、OSD の面(物理 0x500000、1024×600、VYUY)に直接描きます。NES の 256×240 を横 3 倍・縦 2.5 倍にして、前のコマと違う所だけ書きます。
3. **音**: 写真のアプリは起動のときにアンプを止め、音量を無音にしたまま止まります。アプリの機械語を読んで、アンプとミュートのレジスタを同じ値で書き戻し、`/dev/dsp`(OSS)に 22050 Hz で書いています。
4. **USB のコントローラー**: カーネルに HID も入力装置の層も無いので、usbfs(文字装置 189)を `/tmp` に作って、割り込みの転送で直接読みます。遊んでいる途中でコントローラーが効かなくなる症状は、カーネルの EHCI のドライバーが、待ち行列が空になった割り込みの端点をスケジュールから外す作りのためでした(カーネルを逆コンパイルして確かめました)。受け取りの転送を常に 2 つ出しておく形で直しています。
5. **速さ**: 元のままでは 1 秒 35 コマ前後で、CPU は常に 100% でした。背景の描き方を表引きにし(Mac で元の描き方と毎行比べて違いが 0)、1 秒 30 コマで描いて余った時間は眠るようにして、使用率を約 70% にしています。
6. **ゲームを選ぶ画面**: 電源を入れると、`nes/` の `.nes` を並べた画面を出します。ゲームから戻るのは、本体のメニューの長押しか、コントローラーの SELECT+START です。先頭の 4 バイトが iNES の印(`NES` + 0x1A)でないファイルは並べません。
7. **色**: nofrendo の色の表(計算で作る表)では、赤がピンクに、空が薄紫に出ました。FCEUX の既定の表(`t373/pal_fceux.h`)に替え、液晶に出す YUV の変換で赤みを強めています。
8. **点滅するスプライト**: マリオブラザーズはカニの上の段(左右のはさみ)を、同じスプライトの枠で 1 コマごとに位置ごと入れ替えて出します。1 秒 30 コマで描くと片方しか映らず、カニの 4 分の 1 が欠けました。描かないコマのスプライトを覚えておき、1 コマおきに入れ替わる物だけを、次に描くコマで空いた画素に重ねています(`t373/nes_ppu_t373.c` の `flk_*`)。

## 組み立て

`t373/build.sh` で組み立てます(Mac で確かめました)。要る物は [zig](https://ziglang.org/)(0.17.1 で確かめました)です。

```sh
sh t373/build.sh
```

`t373/nesemu` ができます。このリポジトリの元のファイルから組み立てると、Releases のカードに入っている物と 1 バイトも違わない物(sha256 `9e1eb22c…`、v1.1)ができることを確かめています。

- `t373/pal_fceux.h` は [FCEUX](https://github.com/TASEmulators/fceux)(GPL-2.0 以降)の `src/palettes/palettes.h` の既定の表を、6 ビットから 8 ビットに直した物です。

- `third_party/nofrendo_nesemu_linux/` は [18650official/nofrendo_nesemu_linux](https://github.com/18650official/nofrendo_nesemu_linux) の `b0ce28c` の写しです。変えたのは `core/nes/nesinput.c` の 1 か所だけです(ボタンのたびに出る記録の 3 行を外しました)。
- `tools/kbddrain.c`(写真のアプリに戻る前に、溜まったボタンの押下を読み捨てる道具)は、`t373/build.sh` と同じ zig で `-Os -ffreestanding -fno-builtin -nodefaultlibs -static -fno-pic -mno-abicalls -G0 -Wl,-e,rd_start` を付けて組み立てます。
- `host/` は Mac で同じ中身を動かす試験と、上の写真を撮る道具です(ゲームの画面は `sh host/build_host_shot.sh`。選ぶ画面は `host/` で `clang -O2 -w -I../third_party/nofrendo_nesemu_linux/core -o menu_shot menu_shot.c ../third_party/nofrendo_nesemu_linux/core/gui_elem.c`)。

## カードの中身

| ファイル | 中身 |
|---|---|
| `autoexec.sh` | 本体が SD カードを取り付けるたびに動かす台本。`nes/autorun` があれば `nes_boot.sh` を後ろで動かす |
| `nes_boot.sh` | 写真のアプリを止め、選ぶ画面とゲームを繰り返し、終わったらアプリを再開する |
| `nes/nesemu` | エミュレーター本体(`t373/` から組み立てた物) |
| `nes/*.nes` | ゲーム |
| `nes/rom.txt` | 選ぶ画面で初めにカーソルを置くゲームの名前 |
| `kbddrain` | 溜まったボタンの押下を読み捨てる道具 |

## 確かめたこと・確かめていないこと

- 確かめた: 実機(LPF10M01)で、入っている 4 本と、持ち主が自分で吸い出した市販のゲーム(Q*bert。このカードには入れていない)が動くこと、音、本体のボタンと F310 での操作、選ぶ画面、戻る操作。名前の長いファイルと 49 本以上のゲームが並ぶことは、一覧の処理を Linux の FAT16 で試しただけで、実機では試していません。
- v1.1(2026-11-30)で確かめた: 実機で、持ち主が自分で吸い出したマリオブラザーズと Q*bert(このカードには入れていない)の色と、Y での色の切り替え。カニのはさみが両方見えることは、同じ中身を Mac で動かして確かめました(実機の画面ではまだ確かめていません)。
- 確かめていない: ほかのファームウェアのバージョンの機器。

## 決まり

GPL-3.0(元にした nofrendo_nesemu_linux が GPL-3.0 のため)。色の表は FCEUX(GPL-2.0 以降)から取りました。ゲームはそれぞれの作者の決まりに従います(上の表と `sd_card/nes/CREDITS.txt`)。

ONKYO・Terawins とは関係のない、個人の作業です。ONKYO は登録商標です。解析とプログラムは、AI(Anthropic の Claude)と一緒に行いました。
