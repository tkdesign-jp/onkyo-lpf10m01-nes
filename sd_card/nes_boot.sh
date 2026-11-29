#!/bin/sh
# 電源を入れたら NES のエミュレータを動かす(2026-11-27 23:4x、本人「SD カードに入れて電源を入れたら動くように」)。
# 呼ぶ側は SD カードの autoexec.sh(nes/autorun があるときだけ、後ろで動かす)。
# 使い方: sh nes_boot.sh <SD カードの場所(/mnt/sd/p1)>
#  1. 道具を /tmp に写す(SD カードのファイルを開いたままにしない。USB を繋ぐと機器は SD カードを外すので)
#  2. 写真のアプリ(last_app)が動き出すのを待つ(最大 90 秒)。動き出してから 5 秒待つ(画面が出て、修復メニューの見張りが動き出す時間)
#  3. last_app と修復メニューの見張り(repmenu)を一時停止して、ゲームを選ぶ画面(nesemu -m)を出す
#  4. ゲームはメニューのボタンを 2 秒押し続けると終わり、選ぶ画面に戻る。選ぶ画面で BACK TO PHOTOS を選ぶと、
#     押したボタンを kbddrain で読み捨て、repmenu と last_app を再開する
# 動かしたくないときは、始まるときに「戻る」を押し続けるか、SD カードの nes/autorun を消す。
PATH=/bin:/sbin:/usr/bin:/usr/sbin
export PATH
D=$1
T=/tmp/nesboot
L=$T/nes_boot.log
mkdir -p $T
say() {
    echo "$* (`date`)" >> $L
}
say "== nes_boot 開始 SD カード $D(pid $$)"
# 2026-11-28 22:4x 本人「毎回メニューで止めるのを自動化して」: USB を戻すと、フレームは SD カードの autoexec.sh をもう一度動かす。
# 前の nes_boot と nesemu が動いていたら止めて、新しい nesemu で始め直す(前の nes_boot は last_app を止めたまま終わるが、
# この nes_boot がまた止めて、最後に再開する)
if [ -s $T/boot.pid ]; then
    OP=`cat $T/boot.pid`
    if [ "$OP" != "$$" ] && kill -0 $OP 2>/dev/null; then
        say "前の nes_boot $OP を止める"
        # 22:4x: TERM では、nesemu を待っている sh がすぐ終わらず、nesemu が止まった後に続きを動かして last_app を再開した
        #(記録「nes_boot: nesemu の終了コード 143」)。KILL で止める
        kill -KILL $OP
    fi
fi
N=0
while [ -n "`pidof nesemu`" ] && [ $N -lt 10 ]; do
    for X in `pidof nesemu`; do kill -TERM $X; done
    N=`expr $N + 1`
    sleep 1
done
for X in `pidof nesemu`; do kill -KILL $X; done
say "前の nesemu を止めた(待った秒 $N)"
echo $$ > $T/boot.pid
# 2026-11-28 22:2x: 電源を入れたら、ゲームを選ぶ画面を出す(本人「電源を入れた時にゲームセレクトを入れて」)。
# rom.txt は、選ぶ画面で初めに選んでおく名前(前に遊んだゲーム)。ROM は nesemu が選んだ後に SD カードから直接読む
ROM=`cat $D/nes/rom.txt 2>/dev/null`
cp $D/nes/nesemu $T/nesemu
cp $D/kbddrain $T/kbddrain
chmod 755 $T/nesemu $T/kbddrain
md5sum $T/nesemu $T/kbddrain >> $L 2>&1
say "初めの選択 $ROM"
cd /
N=0
P=""
while [ $N -lt 90 ]; do
    P=`pidof last_app`
    if [ -n "$P" ]; then
        break
    fi
    N=`expr $N + 1`
    sleep 1
done
say "last_app のプロセス: $P(待った秒 $N)"
# 修復の台本(autoexec_rescue_menu.sh)が最後に見張りを動かすまで待つ(最大 60 秒)。先に止めないと、ゲームの間に見張りが動き出す
#(NES だけのカードには修復の台本が無いので、待たない)
N=0
while [ -e $D/autoexec_rescue_menu.sh ] && [ $N -lt 60 ]; do
    if [ -n "`pidof repmenu`" ]; then
        break
    fi
    N=`expr $N + 1`
    sleep 1
done
say "repmenu を待った秒 $N"
sleep 5
P=`pidof last_app`
R=`pidof repmenu`
say "止める: last_app $P、repmenu $R"
for X in $P $R; do
    kill -STOP $X
done
# 選ぶ画面 → ゲーム → (メニューの 2 秒長押しで終わる)→ 選ぶ画面、を繰り返す。
# 選ぶ画面で「BACK TO PHOTOS」を選ぶと終了コード 3。0 以外なら繰り返しをやめて写真に戻る
OLD=$ROM
while :; do
    rm -f $T/chosen.txt
    $T/nesemu -m $D/nes "$ROM" > /dev/console 2>&1
    X=$?
    if [ -s $T/chosen.txt ]; then
        ROM=`cat $T/chosen.txt`
    fi
    say "nesemu の終了コード $X(選んだ $ROM)"
    echo "nes_boot: nesemu の終了コード $X" > /dev/console
    if [ $X -ne 0 ]; then
        break
    fi
done
$T/kbddrain >> $L 2>&1
say "kbddrain の終了コード $?"
for X in $R $P; do
    kill -CONT $X
done
say "repmenu と last_app を再開した"
rm -f $T/nesemu $T/rom.nes $T/chosen.txt $T/boot.pid
if [ -d $D/nes ]; then
    # 最後に選んだゲームを、次に電源を入れたときの初めの選択にする(変わったときだけ書く)
    if [ -n "$ROM" ] && [ "$ROM" != "$OLD" ]; then
        echo "$ROM" > $D/nes/rom.txt
    fi
    mkdir -p $D/log
    cat $L >> $D/log/nes_boot.log && : > $L
    sync
fi
