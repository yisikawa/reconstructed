#include "palladium.h"
#include "sound.h"
#include "effect_elements.h"

// Temporary stubs introduced with the Task 3 EffectGroup data model.
// The channel-engine runtime (particle spawn / update / draw / timeline) is
// implemented in Tasks 4-7; until then group updates and drawing are no-ops.
BOOL UpdateEffectFrame(Effect* e)
{
    (void)e;
    return TRUE;
}

BOOL DrawEffectGroup(EffectGroup* g)
{
    (void)g;
    return TRUE;
}

// draw groups, sub-effects, start sounds
BOOL DrawEffectFrame(Effect* e)
{
    for (int i = 0; i < e->groupCount; i++)
        DrawEffectGroup(e->groups[i]);

    for (int i = 0; i < e->subCount; i++)
        DrawEffectFrame(e->subEffects[i]);

    for (int i = 0; i < e->soundCount; i++) {
        SoundElement* s = e->sounds[i];
        if (s && s->chunk && s->started == 0 && s->wave != NULL) {
            s->wave->Play();
            s->started = 1;
        }
    }
    return TRUE;
}
