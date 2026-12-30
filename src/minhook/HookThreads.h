#pragma once
// Every plugin links its own MinHook and Framework has the setting, so it is passed on as an environment variable of the
// game: "1" = list only the game's own threads.
#define FUSION_OWN_THREADS_VARIABLE L"FUSION_HOOKS_OWN_THREADS"

#ifdef __cplusplus
extern "C" {
#endif

// What finding the threads to pause has cost this DLL so far.
typedef struct FusionHookThreadLists {
    unsigned int lists;
    unsigned int threads;
    double milliseconds;
} FusionHookThreadLists;

FusionHookThreadLists FusionHookThreadStats(void);

#ifdef __cplusplus
}
#endif
