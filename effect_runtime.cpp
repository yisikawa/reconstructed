#include "palladium.h"
#include "sound.h"
#include "effect_elements.h"

BOOL UpdateParticle(EffectGroup* g, Particle* p)
{
    if (p->age < g->particleLife) {
        if (g->table3[2]) {
            p->pos[0] += p->dpos[0];
            p->pos[1] += p->dpos[1];
            p->pos[2] += p->dpos[2];
        }
        if (g->table3[5]) {
            p->rot[0] += p->drot[0];
            p->rot[1] += p->drot[1];
            p->rot[2] += p->drot[2];
        }
        if (g->table3[8]) {
            p->scale[0] += p->dscale[0];
            p->scale[1] += p->dscale[1];
            p->scale[2] += p->dscale[2];
        }
        if (g->table3[0x27]) p->uv[0] += p->duv[0];
        if (g->table3[0x28]) p->uv[1] += p->duv[1];
        p->age++;
    }
    return TRUE;
}

// particle emitter / updater
BOOL UpdateParticleSystem(EffectGroup* g)
{
    if (!g->chunk || !g->list2 || *g->list2 == '\0') return FALSE;

    if (g->curFrame < g->duration) {
        if (g->curFrame % ((int)*(WORD*)(g->chunk + 0x76) + 1) == 0) {
            int maxSpawn = (int)*(BYTE*)(g->chunk + 0x78);
            for (int n = 0; n <= maxSpawn; n++) {
                Particle* p = new Particle();
                ZeroMemory(p, sizeof(Particle));

                float basePos[3] = { 0.0f, 0.0f, 0.0f };
                BYTE* r = NULL;

                if ((r = g->table2[1]) != NULL) {
                    basePos[0] = *(float*)(r + 0x14);
                    basePos[1] = *(float*)(r + 0x18);
                    basePos[2] = *(float*)(r + 0x1c);
                    p->pos[0] = basePos[0];
                    p->pos[1] = basePos[1];
                    p->pos[2] = basePos[2];
                }
                if ((r = g->table2[2]) != NULL) {
                    p->dpos[0] += *(float*)(r + 4);
                    p->dpos[1] += *(float*)(r + 8);
                    p->dpos[2] += *(float*)(r + 0x0c);
                }
                if ((r = g->table2[3]) != NULL) {
                    p->dpos[0] += Rand01() * *(float*)(r + 4);
                    p->dpos[1] += Rand01() * *(float*)(r + 8);
                    p->dpos[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x0b]) != NULL) {
                    p->drot[0] += *(float*)(r + 4);
                    p->drot[1] += *(float*)(r + 8);
                    p->drot[2] += *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x0c]) != NULL) {
                    p->drot[0] += Rand01() * *(float*)(r + 4);
                    p->drot[1] += Rand01() * *(float*)(r + 8);
                    p->drot[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x12]) != NULL) {
                    p->dscale[0] += *(float*)(r + 4);
                    p->dscale[1] += *(float*)(r + 8);
                    p->dscale[2] += *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x13]) != NULL) {
                    p->dscale[0] += Rand01() * *(float*)(r + 4);
                    p->dscale[1] += Rand01() * *(float*)(r + 8);
                    p->dscale[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[6]) != NULL) {
                    // random sphere position offset: radius range [rec+8, rec+8+rec+4]
                    // rotated by a random yaw/pitch/roll
                    float radius = *(float*)(r + 8) + Rand01() * *(float*)(r + 4);
                    float roll   = Rand01() * 6.283185f;
                    float pitch  = Rand01() * 6.283185f;
                    float yaw    = Rand01() * 6.283185f;
                    D3DXMATRIX rm;
                    D3DXVECTOR3 v;
                    D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll);
                    D3DXVECTOR3 unit(radius, 0.0f, 0.0f);
                    D3DXVec3TransformCoord(&v, &unit, &rm);
                    p->pos[0] += v.x;
                    p->pos[1] += v.y;
                    p->pos[2] += v.z;
                }

                float speed = 0.0f;
                if ((r = g->table2[0x08]) != NULL) speed = *(float*)(r + 4);
                if ((r = g->table2[0x41]) != NULL) speed += Rand01() * *(float*)(r + 4);

                if ((r = g->table2[0x07]) != NULL) {
                    // random direction: unit X rotated by random yaw/pitch/roll,
                    // scaled per axis, normalized
                    float roll   = Rand01() * 6.283185f;
                    float pitch  = Rand01() * 6.283185f;
                    float yaw    = Rand01() * 6.283185f;
                    D3DXMATRIX rm;
                    D3DXVECTOR3 dir;
                    D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll);
                    D3DXVECTOR3 unit(1.0f, 0.0f, 0.0f);
                    D3DXVec3TransformCoord(&dir, &unit, &rm);
                    dir.x *= *(float*)(r + 0x0c);
                    dir.y *= *(float*)(r + 0x10);
                    dir.z *= *(float*)(r + 0x14);
                    D3DXVec3Normalize(&dir, &dir);
                    float dist = (float)(g->particleLife + 1) * speed;
                    p->pos[0] += dir.x * dist;
                    p->pos[1] += dir.y * dist;
                    p->pos[2] += dir.z * dist;
                    p->dpos[0] -= dir.x * speed;
                    p->dpos[1] -= dir.y * speed;
                    p->dpos[2] -= dir.z * speed;
                }

                if ((r = g->table2[0x09]) != NULL) {
                    p->rot[0] = *(float*)(r + 4);
                    p->rot[1] = *(float*)(r + 8);
                    p->rot[2] = *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x0a]) != NULL) {
                    p->rot[0] += Rand01() * *(float*)(r + 4);
                    p->rot[1] += Rand01() * *(float*)(r + 8);
                    p->rot[2] += Rand01() * *(float*)(r + 0x0c);
                }

                p->scale[0] = p->scale[1] = p->scale[2] = 1.0f;
                if ((r = g->table2[0x0f]) != NULL) {
                    p->scale[0] = *(float*)(r + 4);
                    p->scale[1] = *(float*)(r + 8);
                    p->scale[2] = *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x10]) != NULL) {
                    p->scale[0] += Rand01() * *(float*)(r + 4);
                    p->scale[1] += Rand01() * *(float*)(r + 8);
                    p->scale[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x11]) != NULL) {
                    float rv = Rand01() * *(float*)(r + 4);
                    p->scale[0] += rv;
                    p->scale[1] += rv;
                    p->scale[2] += rv;
                }

                if ((r = g->table2[0x1f]) != NULL) {
                    float f1  = *(float*)(r + 4);
                    float f2  = *(float*)(r + 8);
                    float f6  = *(float*)(r + 0x0c);
                    int   div = *(int*)(r + 0x2c);
                    float f2b = *(float*)(r + 0x14);
                    float f3  = *(float*)(r + 0x20);
                    float f4  = *(float*)(r + 0x24);
                    float rad = Rand01() * f1 + f2;
                    float ang = ((float)g->spawnCounter * 6.283185f) / (float)(div + 1);
                    float rnd = Rand01() * f4;
                    p->pos[0] += (float)cos(ang) * f6 * rad;
                    p->pos[1] += rnd + f3;
                    p->pos[2] += (float)sin(ang) * f2b * rad;
                }

                if (!g->table2[0x07] && (g->table2[0x08] || g->table2[0x41])) {
                    // move along direction from base position at constant speed
                    float dx = p->pos[0] - basePos[0];
                    float dy = p->pos[1] - basePos[1];
                    float dz = p->pos[2] - basePos[2];
                    float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 > 0.0f) {
                        float inv = 1.0f / d2;
                        float ux = (float)sqrt(dx * dx * inv); if (dx < 0.0f) ux = -ux;
                        float uy = (float)sqrt(dy * dy * inv); if (dy < 0.0f) uy = -uy;
                        float uz = (float)sqrt(dz * dz * inv); if (dz < 0.0f) uz = -uz;
                        p->dpos[0] += ux * speed;
                        p->dpos[1] += uy * speed;
                        p->dpos[2] += uz * speed;
                    }
                }

                if ((r = g->table3[0x27]) != NULL) p->duv[0] = *(float*)(r + 4);
                if ((r = g->table3[0x28]) != NULL) p->duv[1] = *(float*)(r + 4);

                p->age = 0;
                g->particles[g->particleCount] = p;
                g->particleCount++;
                g->spawnCounter++;
            }
        }
        g->curFrame++;
    }

    for (int i = 0; i < g->particleCount; i++)
        UpdateParticle(g, g->particles[i]);

    int i = 0;
    while (i < g->particleCount) {
        if (g->particles[i]->age < g->particleLife) {
            i++;
        } else {
            delete g->particles[i];
            memmove(&g->particles[i], &g->particles[i + 1],
                    (g->particleCount - i - 1) * sizeof(Particle*));
            g->particleCount--;
        }
    }
    return TRUE;
}

// draw a particle sprite (keyframed channels + world matrix)
BOOL DrawParticleSprite(EffectGroup* g, Particle* p)
{
    if (!g->chunk) return FALSE;
    if (p->age < g->particleLife) {
        float t = (float)p->age / (float)(g->particleLife + 1);

        float pos[3]   = { p->pos[0], p->pos[1], p->pos[2] };
        float rot[3]   = { p->rot[0], p->rot[1], p->rot[2] };
        float scale[3] = { p->scale[0], p->scale[1], p->scale[2] };

        if (g->table2[0x1e]) {
            DWORD mask = *(DWORD*)(g->table2[0x1e] + 4);
            g_pD3DDevice->SetRenderState(D3DRS_BLENDOP,
                (mask & 2) ? D3DBLENDOP_REVSUBTRACT : D3DBLENDOP_ADD);
            g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND,
                (mask & 4) ? D3DBLEND_INVSRCALPHA : D3DBLEND_ONE);
        }

        if (g->table2[0x21] && g->table5[0x21]) pos[0] = InterpKeyframe((float*)g->table5[0x21], t);
        if (g->table2[0x22] && g->table5[0x22]) pos[1] = InterpKeyframe((float*)g->table5[0x22], t);
        if (g->table2[0x23] && g->table5[0x23]) pos[2] = InterpKeyframe((float*)g->table5[0x23], t);

        if (g->table2[0x24] && g->table5[0x24]) rot[0] = InterpKeyframe((float*)g->table5[0x24], t);
        if (g->table2[0x25] && g->table5[0x25]) rot[1] = InterpKeyframe((float*)g->table5[0x25], t);
        if (g->table2[0x26] && g->table5[0x26]) rot[2] = InterpKeyframe((float*)g->table5[0x26], t);

        if (g->table2[0x27] && g->table5[0x27]) scale[0] = InterpKeyframe((float*)g->table5[0x27], t);
        if (g->table2[0x28] && g->table5[0x28]) scale[1] = InterpKeyframe((float*)g->table5[0x28], t);
        if (g->table2[0x29] && g->table5[0x29]) scale[2] = InterpKeyframe((float*)g->table5[0x29], t);

        if (g->table2[0x16] && g->element) {
            DWORD c = *(DWORD*)(g->table2[0x16] + 4);
            g->element->SwapRedBlue(c);
            g->element->SetAlpha((float)((c >> 24) & 0xff) / 255.0f);
        }
        if (g->table2[0x2a] && g->table5[0x2a] && g->element)
            g->element->SetBlue(InterpKeyframe((float*)g->table5[0x2a], t));
        if (g->table2[0x2b] && g->table5[0x2b] && g->element)
            g->element->SetGreen(InterpKeyframe((float*)g->table5[0x2b], t));
        if (g->table2[0x2c] && g->table5[0x2c] && g->element)
            g->element->SetRed(InterpKeyframe((float*)g->table5[0x2c], t));
        if (g->table2[0x2d] && g->table5[0x2d] && g->element)
            g->element->SetAlpha(InterpKeyframe((float*)g->table5[0x2d], t));

        float uv[2] = { p->uv[0], p->uv[1] };
        if (g->table2[0x2e] && g->table5[0x2e]) uv[0] = InterpKeyframe((float*)g->table5[0x2e], t);
        if (g->table2[0x2f] && g->table5[0x2f]) uv[1] = InterpKeyframe((float*)g->table5[0x2f], t);
        if (g->element) {
            g->element->m_uvU = uv[0];
            g->element->m_uvV = uv[1];
        }

        D3DXMATRIX matWorld, matTmp;
        D3DXMatrixIdentity(&matWorld);
        D3DXMatrixScaling(&matTmp, scale[0], scale[1], scale[2]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixRotationY(&matTmp, rot[1]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixRotationX(&matTmp, rot[0]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixRotationZ(&matTmp, rot[2]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixTranslation(&matTmp, pos[0], pos[1], pos[2]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);

        g_pD3DDevice->SetTransform(D3DTS_WORLD, &matWorld);
        if (g->element) g->element->Draw(t);
    }
    return TRUE;
}

// set render states and draw all particles of a group
BOOL DrawEffectGroup(EffectGroup* g)
{
    if (!g->chunk) return FALSE;

    g_pD3DDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    g_pD3DDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE4X);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE4X);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    g_pD3DDevice->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    g_pD3DDevice->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);

    for (int i = 0; i < g->particleCount; i++) {
        g_pD3DDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        g_pD3DDevice->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        g_pD3DDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
        DrawParticleSprite(g, g->particles[i]);
    }
    return TRUE;
}

// timeline processing + group/sub-effect/sound updates
BOOL UpdateEffectFrame(Effect* e)
{
    if (!e->mainChunk) return FALSE;

    BYTE* rec = e->timeline;
    if (rec && *rec != '\0') {
        short delta = *(short*)(rec + 4);
        short arg   = *(short*)(rec + 6);
        if (e->eventTime <= e->frame) {
            do {
                if (*rec == 0) break;
                if (*rec == 2) {
                    CreateEffectGroup(e, (int)arg, *(int*)(rec + 8));
                } else if (*rec == 3) {
                    SpawnSubEffect(e, (int)arg, *(int*)(rec + 8));
                } else if (*rec == 0x0a || *rec == 0x0b || *rec == 0x4a || *rec == 0x53 || *rec == 0x60) {
                    // Sound events with identical 0x20-byte record layout:
                    // 0x0b in original data; 0x0a/0x4a/0x53/0x60 in newer FFXI data
                    // (e.g. 3066 エスケプ, 4992 デジョン, 2914 バイグニス, 3310 レベルアップ, 3115 バリスタ)
                    SpawnSoundElement(e, (int)arg, *(int*)(rec + 8));
                }
                rec += (signed char)rec[1] * 4;
                e->timeline = rec;
                e->eventTime += (int)delta;
                delta = *(short*)(rec + 4);
                arg   = *(short*)(rec + 6);
            } while (e->eventTime <= e->frame && *rec != 0);
        }
        e->frame++;
    }

    for (int i = 0; i < e->groupCount; i++)
        UpdateParticleSystem(e->groups[i]);

    for (int i = 0; i < e->subCount; i++)
        UpdateEffectFrame(e->subEffects[i]);

    for (int i = 0; i < e->soundCount; i++) {
        SoundElement* s = e->sounds[i];
        if (s && s->chunk && s->curTime < s->maxTime)
            s->curTime++;
    }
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
