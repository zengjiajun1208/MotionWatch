/*
 * config.h —— 全项目唯一的参数来源，全部写成宏，编译期写死
 *
 * 没有 cls_config 对象、没有 edit_set、没有 params_load、没有 process、
 * 没有命令行、没有 motion.conf、没有 config_dir、没有热更新、没有写回。
 * 各模块直接 #include "config.h" 读宏；改参数 = 改这里 + make。
 *
 * 取值参考 参数.txt（室内 640x480 @ 15fps），需要打开的功能已在下面打开，
 * 测试时自己调这里的宏即可。
 */
#pragma once

/* ---------------- 1. 系统 ---------------- */
#define CFG_LOG_FILE                "./motion_slim2.log"
#define CFG_LOG_LEVEL               3       /* 1=ERR 2=+WRN 3=+INF 4=+DBG */
#define CFG_TARGET_DIR              "./media"
#define CFG_DAEMON                  0       /* 1=以守护进程方式运行（fork+setsid） */
#define CFG_WATCHDOG_TMO            30      /* 秒，代码里换算成帧数 */
#define CFG_DEVICE_TMO              15      /* 掉线多少秒后重连 */
#define CFG_RECONNECT_SLEEP_SEC     5

/* ---------------- 2. 相机（只 V4L2） ---------------- */
#define CFG_V4L2_DEVICE             "/dev/video0"
#define CFG_WIDTH                   640
#define CFG_HEIGHT                  480
#define CFG_FRAMERATE               15
#define CFG_V4L2_BUFFERS            4
#define CFG_V4L2_FORMAT             "YUYV"  /* YUYV / MJPG / YU12，失败自动试其它 */
#define CFG_V4L2_TIMEOUT_MS         2000    /* poll 超时，兼看门狗 */
/* 驱动控件写死为空：不设置任何 V4L2 控件（原项目 v4l2_params 的替代品） */
#define CFG_V4L2_CTRL_COUNT         0

/* ---------------- 3. 运动检测 ---------------- */
#define CFG_NOISE_LEVEL             20      /* 参数.txt 第 5 行：室内 20 */
#define CFG_NOISE_TUNE              1       /* 每秒自动校准一次 */
#define CFG_THRESHOLD               3000    /* 640*480 的 1% */
#define CFG_THRESHOLD_MAXIMUM       0       /* 0 = 自动 w*h*3/2 */
#define CFG_THRESHOLD_TUNE          0       /* 阈值自适应，关 */
#define CFG_DESPECKLE_FILTER        "EedDl"
#define CFG_MIN_BLOB_SIZE           64
#define CFG_SMART_MASK_SPEED        5       /* 智能掩码，参数.txt 第 76 行 */
#define CFG_LIGHTSWITCH_PERCENT     40      /* 参数.txt 第 24 行 */
#define CFG_LIGHTSWITCH_FRAMES      5
#define CFG_MINIMUM_MOTION_FRAMES   3
#define CFG_STATIC_OBJECT_TIME      15      /* accept_timer，参数.txt 第 22 行 */
#define CFG_EVENT_GAP               15
#define CFG_PRE_CAPTURE             3
#define CFG_POST_CAPTURE            10
#define CFG_RING_SIZE               30
#define CFG_AREA_DETECT             ""      /* 九宫格区域，空=关闭 */

/* ---------------- 4. 定时任务（常量表，替代 schedule_params 字符串） ---------------- */
#define CFG_PAUSE                   "schedule"  /* on/off/schedule */
/* 7 天 × {启用, 起始时, 起始分, 结束时, 结束分}；顺序 日一二三四五六 */
#define CFG_SCHEDULE_TABLE { \
    {1, 0, 0, 23, 59}, \
    {1, 0, 0, 23, 59}, \
    {1, 0, 0, 23, 59}, \
    {1, 0, 0, 23, 59}, \
    {1, 0, 0, 23, 59}, \
    {1, 0, 0, 23, 59}, \
    {1, 0, 0, 23, 59}  \
}
#define CFG_CLEANDIR_ENABLE         0       /* 目录清理，关 */
#define CFG_CLEANDIR_MAX_AGE_DAYS   7

/* ---------------- 5. 图片输出 ---------------- */
#define CFG_PICTURE_OUTPUT          "on"    /* off/on/first/best/center */
#define CFG_PICTURE_TYPE            "jpeg"
#define CFG_PICTURE_QUALITY         75
#define CFG_SNAPSHOT_INTERVAL       0       /* 秒，0=关闭 */
#define CFG_TIMELAPSE_INTERVAL      0       /* 帧，0=关闭 */

/* ---------------- 6. 录像输出 ---------------- */
#define CFG_MOVIE_OUTPUT            1
#define CFG_MOVIE_CONTAINER         "mkv"   /* 参数.txt 第 120 行 */
#define CFG_MOVIE_BPS               400000
#define CFG_MOVIE_QUALITY           60
#define CFG_MOVIE_MAX_TIME          120
#define CFG_MOVIE_ALL_FRAMES        1
#define CFG_MOVIE_GOP               15      /* 关键帧间隔，参数.txt 第 27 行 */
#define CFG_MOVIE_FILENAME          "%Y%m%d%H%M%S"

/* ---------------- 7. HTTP 浏览 / MJPEG ---------------- */
#define CFG_WEB_PORT                8080
#define CFG_WEB_BOUNDARY            "BoundaryString"
#define CFG_WEB_STREAM_FPS          10
#define CFG_WEB_QUALITY             70
#define CFG_WEB_AUTH                0       /* 1=开启 Basic 认证 */
#define CFG_WEB_USER                "admin"
#define CFG_WEB_PASSWORD            "motion"
#define CFG_STREAM_MOTION           0       /* 无事件降到 1fps */
#define CFG_STREAM_MOTION_FPS       1

/* ---------------- 8. 网页动作（替代 webcontrol_actions 子参数组） ---------------- */
#define CFG_WEB_ACTION_PAUSE        1
#define CFG_WEB_ACTION_SNAPSHOT     1
#define CFG_WEB_ACTION_RESTART      1
#define CFG_WEB_ACTION_EVENT        1
#define CFG_WEB_ACTION_CONFIG       0       /* 配置写死，永远不允许网页改配置 */

/* ---------------- 9. 脚本钩子（空 = 不执行） ---------------- */
#define CFG_ON_EVENT_START          ""
#define CFG_ON_EVENT_END            ""
#define CFG_ON_PICTURE_SAVE         ""
#define CFG_ON_MOVIE_START          ""
#define CFG_ON_MOVIE_END            ""
#define CFG_ON_MOTION_DETECTED      ""
#define CFG_ON_CAMERA_LOST          ""
#define CFG_ON_CAMERA_FOUND         ""

/* ---------------- 10. 文字叠加（draw 模块已删，仅保留事件 ID 格式） ---------------- */
#define CFG_TEXT_EVENT              "%Y%m%d%H%M%S"
