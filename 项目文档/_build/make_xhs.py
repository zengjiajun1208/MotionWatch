# -*- coding: utf-8 -*-
"""生成小红书用黄底黑字竖版图集（1080x1440，5 张）。用完即删。"""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8", errors="replace")

BASE = Path(r"e:/嵌入式项目/视频监控项目自研版/motion_slim2/项目文档")
OUT = BASE / "小红书"
OUT.mkdir(parents=True, exist_ok=True)
TMP = Path(tempfile.gettempdir()) / "vms_xhs"
TMP.mkdir(parents=True, exist_ok=True)
EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

CSS = """
*{box-sizing:border-box}
html,body{margin:0;padding:0;background:#fff}
.page{width:1080px;height:1440px;background:#fff45c;color:#111;overflow:hidden;
      padding:104px 72px 92px;position:relative;
      font-family:"Microsoft YaHei","PingFang SC","SimHei",sans-serif}
h1{margin:0 0 62px;text-align:center;font-size:96px;font-weight:700;
   letter-spacing:8px;line-height:1.3}
.content{font-size:50px;line-height:1.8;text-align:justify;
         text-justify:inter-ideograph;letter-spacing:1px}
.content p{margin:0 0 28px}
.list{font-size:36px;line-height:1.76;text-align:left;letter-spacing:.5px}
.list div{margin:0 0 16px}
.list b{font-weight:700}
.pg{position:absolute;right:66px;bottom:52px;font-size:25px;
    color:rgba(0,0,0,.4);letter-spacing:3px}
.cover h1{font-size:74px;margin:36px 0 46px;letter-spacing:4px}
.cover .sub{font-size:47px;line-height:1.72;text-align:center;font-weight:700;margin-bottom:74px}
.cover .content{font-size:47px;line-height:1.9}
.cover .tag{margin-top:64px;text-align:center;font-size:32px;letter-spacing:4px;font-weight:700}
.dense .content{font-size:46px;line-height:1.74}
.dense .content p{margin:0 0 24px}
#probe{position:absolute;left:-9999px;top:-9999px}
"""


def page_div(title, body, idx, kind=""):
    cls = ("page " + kind).strip() if kind else "page"
    return (
        '<div class="' + cls + '">'
        '<h1>' + title + '</h1>'
        '<div class="content">' + body + '</div>'
        '<div class="pg">' + ("%02d / 05" % idx) + '</div>'
        '<div id="probe"></div>'
        '</div>'
    )


PROBE_JS = ('<script>document.getElementById("probe").textContent="H="+'
            'Math.round(document.querySelector(".content").getBoundingClientRect().bottom);'
            '</script>')


def page_html(title, body, idx, kind=""):
    return (
        '<!doctype html><html lang="zh-CN"><head><meta charset="utf-8">'
        '<style>' + CSS + '</style></head><body>'
        + page_div(title, body, idx, kind)
        + PROBE_JS + '</body></html>'
    )


pages = []

pages.append(("01_封面.png", "视频运动检测系统", """
<div class="sub">基于 Linux V4L2 的<br>事件驱动运动检测监控项目</div>
<p>一套可以直接编译运行的 C++17 嵌入式项目：摄像头采集、帧差运动检测、事件录像、网页实时预览，全部在一个单进程里打通。</p>
<p>适合嵌入式 / Linux / C++ 学习者、毕业设计与简历项目，也适合在此基础上做二次开发。</p>
<div class="tag">V4L2 · FFmpeg · MJPEG · C++17 · 完整文档</div>
""", "cover"))

pages.append(("02_项目介绍.png", "项目介绍", """
<p>本项目面向 Linux 嵌入式板卡，基于 V4L2 与 C++17 实现单路视频运动检测。</p>
<p>采集端统一 YUV420P 像素格式；检测端用帧差、形态学去噪与连通域分析判定运动，配合光照突变抑制、智能掩码、噪声自校准降低误报。</p>
<p>连续运动触发事件：预录回溯、MKV/H.264 录像、静默补录、超时切片。浏览器打开 8080 端口即可查看 MJPEG 实时画面。</p>
""", ""))

pages.append(("03_核心功能.png", "核心功能", """
<div class="list">
<div><b>· 采集</b>　V4L2 mmap 4 缓冲，三种格式统一 YUV420P</div>
<div><b>· 检测</b>　帧差 + 形态学去噪 + 连通域 + 噪声自校准</div>
<div><b>· 抗误报</b>　光照突变跳帧、智能掩码、参考帧观察期</div>
<div><b>· 录像</b>　30 槽环形、3 帧预录、10 帧补录、120 秒切片</div>
<div><b>· 编码</b>　FFmpeg + libx264，MKV/H.264 录像</div>
<div><b>· 预览</b>　8080 端口 MJPEG，有人看才压帧，最新帧覆盖</div>
<div><b>· 控制</b>　网页暂停 / 抓拍 / 触发事件 / 重启</div>
<div><b>· 稳定</b>　掉线重连、30 秒看门狗、优雅退出</div>
</div>
""", "list"))

pages.append(("04_技术栈.png", "技术栈", """
<div class="list">
<div><b>· 语言 / 构建</b>　C++17、GNU Make、pkg-config</div>
<div><b>· 内核接口</b>　V4L2 ioctl / mmap / poll、POSIX 信号</div>
<div><b>· 像素与颜色</b>　YUV420P、YUYV、MJPG、BT.601 换算</div>
<div><b>· 编解码</b>　libjpeg、FFmpeg、libx264、H.264、MKV</div>
<div><b>· 网络预览</b>　libmicrohttpd、HTTP/1.x、MJPEG 多段流</div>
<div><b>· 并发</b>　std::thread、atomic、mutex、条件变量</div>
<div><b>· 日志</b>　spdlog 双 sink，滚动文件 10 MiB × 3</div>
<div><b>· 工程化</b>　72 个编译期配置宏、分层目录、clangd 配置</div>
</div>
""", "list"))

pages.append(("05_交付清单.png", "交付清单", """
<p>完整 C++ 工程：11 个源文件、11 个头文件，按 app / common / config / modules 分层，38 行 Makefile 一键编译。</p>
<p>《项目剖析说明书》六卷加附录：逐文件逐函数走读、调用链、字节级协议、事件状态机、设计取舍与勘误表；另有技术栈总述与各层 README。</p>
<p>阅读版是离线单文件 HTML，目录可层级折叠、代码高亮、可打印 PDF。买家看能力边界，学习者按卷下钻，写简历的人直接取量化表述。</p>
""", "dense"))

# 整套预览模板（可直接改文字，再让我重新导图）
all_pages = "\n".join(
    page_div(title, body, i + 1, kind).replace('<div id="probe"></div>', "")
    for i, (_, title, body, kind) in enumerate(pages)
)
(OUT / "图集源文件.html").write_text(
    '<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><style>'
    + CSS + 'body{background:#e9edf2}.page{margin:24px auto;box-shadow:0 6px 24px rgba(0,0,0,.14)}'
    + '</style></head><body>' + all_pages + '</body></html>',
    encoding="utf-8",
)

common = [EDGE, "--headless=new", "--disable-gpu", "--no-sandbox", "--no-first-run",
          "--disable-extensions", "--disable-background-networking"]

for i, (filename, title, body, kind) in enumerate(pages, 1):
    src = TMP / ("p%d.html" % i)
    src.write_text(page_html(title, body, i, kind), encoding="utf-8")
    url = src.as_uri()

    d = subprocess.run(common + ["--virtual-time-budget=2500", "--dump-dom", url],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=90)
    m = re.search(r"H=(\d+)", d.stdout.decode("utf-8", "replace"))
    bottom = int(m.group(1)) if m else -1

    png = TMP / ("p%d.png" % i)
    if png.exists():
        png.unlink()
    subprocess.run(common + ["--hide-scrollbars", "--force-device-scale-factor=1",
                             "--window-size=1080,1440", "--screenshot=" + str(png), url],
                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
    assert png.exists(), filename + ": NO_PNG"
    dst = OUT / filename
    shutil.copyfile(png, dst)
    flag = "OVERFLOW" if bottom > 1370 else "ok"
    print("%-22s content_bottom=%4d  %-8s bytes=%d" % (filename, bottom, flag, dst.stat().st_size))
    assert 0 < bottom <= 1370, filename + ": 文字溢出页面"

print("ALL 5 PAGES OK")
