#!/bin/sh
# NES だけの SD カード(2026-11-28)。フォトフレームは SD カードを挿したとき・電源を入れたとき・USB が外れたときに、これを動かす。
# nes/autorun があれば、NES のエミュレータを後ろで動かす(nes_boot.sh)。
# 同じカードに修復の台本 autoexec_rescue_menu.sh を置いたときは、それも動かす。
PATH=/bin:/sbin:/usr/bin:/usr/sbin
export PATH
D=`dirname $0`
# 22:4x: シリアルの受け口(serial_agent.sh)を 1 つだけ動かす。Pi からカードを出し入れせずに命令を送るため
#(22:5x: カードの受け口が新しくなったときに入れ替わるように、動いている物は止めてから毎回始め直す)
if [ -e $D/serial_agent.sh ]; then
    A=`cat /tmp/serial_agent.pid 2>/dev/null`
    if [ -n "$A" ] && kill -0 $A 2>/dev/null; then
        kill -KILL $A
    fi
    cp $D/serial_agent.sh /tmp/serial_agent.$$.sh
    sh /tmp/serial_agent.$$.sh < /dev/null > /dev/null 2>&1 &
    echo $! > /tmp/serial_agent.pid
fi
if [ -e $D/nes/autorun ]; then
    # 台本を /tmp に写してから動かす(USB を繋ぐと機器は SD カードを外すので、SD カードの台本を読みながら動かさない)。
    # 22:4x: 写す先の名前を毎回変える(前の nes_boot が読んでいる途中のファイルを上書きしないように)
    cp $D/nes_boot.sh /tmp/nes_boot.$$.sh
    sh /tmp/nes_boot.$$.sh $D < /dev/null > /dev/null 2>&1 &
fi
if [ -e $D/autoexec_rescue_menu.sh ]; then
    exec sh $D/autoexec_rescue_menu.sh
fi
