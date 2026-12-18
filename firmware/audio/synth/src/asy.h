/* synth 对外接口：资源生命周期、循环播放、单参数设置/查询/调整。
 * 纯 C、无平台头；sample 由调用者按音频节拍拉取，不由本层写 MMIO。 */
#ifndef ASY_API_H
#define ASY_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ASY_OK = 0,
    ASY_ERR_PARAM = 1,      /* 未知参数 id */
    ASY_ERR_RANGE = 2,      /* 值/增量越界，原值保持不变 */
    ASY_ERR_NULL  = 3,      /* 输出指针为空 */
    ASY_ERR_RESOURCE = 4,   /* 内嵌乐谱/音色资源校验失败 */
    ASY_ERR_STATE = 5,      /* 生命周期不允许该操作 */
    ASY_ERR_DIRTY = 6,      /* 当前音色有未保存修改 */
    ASY_ERR_FULL = 7,       /* 32 个音色槽已满 */
    ASY_ERR_NAME = 8,       /* 名字非法或重名 */
    ASY_ERR_RENAME = 9,     /* 已命名音色不允许重命名 */
    ASY_ERR_TYPE = 10       /* 该字段是枚举，不能 adjust */
} asy_status;

typedef enum {
    ASY_PARAM_DELAY_MS = 0,     /* 0..200 ms，默认 160；0 关闭 */
    ASY_PARAM_DELAY_SOUNDS,     /* 1..4，总声音数（原声+回声），默认 1 */
    ASY_PARAM_DELAY_DECAY,      /* 0..75 %，第一层回声幅度，默认 50 */
    ASY_PARAM_DETUNE_SOUNDS,    /* 1..3，每轨振荡器副本数，默认 1 */
    ASY_PARAM_DETUNE_CENTS,     /* 0..50 cents，单侧偏移，默认 12 */
    ASY_PARAM_COUNT
} asy_param_id;

typedef struct {
    int32_t min;
    int32_t max;
    int32_t def;
    const char *unit;
} asy_param_desc;

/* 集中维护的范围表；未知 id 返回 NULL。只读、静态生命周期。 */
const asy_param_desc *asy_param_desc_of(asy_param_id id);

/* 单参数接口：越界一律拒绝（不静默 clamp），未知 id/NULL 指针有独立错误码。 */
asy_status asy_set_param(asy_param_id id, int32_t value);
asy_status asy_get_param(asy_param_id id, int32_t *out);
/* 相对调整：delta 可为负；中间值溢出或结果越界都返回 RANGE 且不修改。 */
asy_status asy_adjust_param(asy_param_id id, int32_t delta);
/* 五个参数全部恢复默认值并清空回声历史；不改变播放位置。 */
asy_status asy_params_reset(void);

/* 绑定内嵌的单轨循环资源、复位参数/声部/音序器/回声/噪声，默认开启 loop。
 * 可重复调用；返回 ASY_ERR_RESOURCE 时 asy_error() 给细分码，输出保持中点。 */
asy_status asy_init(void);
/* 保留当前参数，只复位播放位置、声部、音序器、回声与噪声。 */
asy_status asy_restart(void);
/* 循环开关只接受 0/1。关闭后在曲尾返回中点；再打开可从曲尾切入下一遍。 */
asy_status asy_set_loop(int32_t enabled);

/* 拉取一个样本（0..255）。不等待、不访问 MMIO、不阻塞。 */
uint8_t asy_next_sample(void);
uint8_t asy_error(void);               /* 最近一次 init 的资源细分码，0=正常 */
uint8_t asy_tracks(void);              /* 绑定资源的轨数（本构建为 1） */
uint8_t asy_active_voices(void);
uint32_t asy_length_samples(void);     /* 本旋律一遍的样本数 */
uint32_t asy_position_samples(void);   /* 当前遍内位置；曲尾等于 length */
uint32_t asy_passes(void);             /* 已从头循环的次数，第一遍为 0 */
uint8_t asy_looping(void);

#ifdef __cplusplus
}
#endif

#endif /* ASY_API_H */
