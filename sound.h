#pragma once

#include "palladium.h"

class WaveBuffer;

class WaveVoiceCallback : public IXAudio2VoiceCallback
{
public:
    explicit WaveVoiceCallback(WaveBuffer* owner) : m_owner(owner) {}

    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32 BytesRequired) override { (void)BytesRequired; }
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnStreamEnd() override {}
    void STDMETHODCALLTYPE OnBufferStart(void* pBufferContext) override { (void)pBufferContext; }
    void STDMETHODCALLTYPE OnBufferEnd(void* pBufferContext) override;
    void STDMETHODCALLTYPE OnLoopEnd(void* pBufferContext) override { (void)pBufferContext; }
    void STDMETHODCALLTYPE OnVoiceError(void* pBufferContext, HRESULT Error) override { (void)pBufferContext; (void)Error; }

private:
    WaveBuffer* m_owner;
};

class WaveBuffer
{
public:
    WaveBuffer();
    virtual ~WaveBuffer();

    virtual int InitPlayback() = 0;             // slot 1
    virtual int FirstFill() = 0;                // slot 2
    virtual int ReadData(char* buffer) = 0;     // slot 3
    virtual DWORD ThreadProc() = 0;             // slot 4
    virtual int SaveWaveData(HANDLE hFile) = 0; // slot 5

    BOOL Init(LPCSTR filename, const char* header);
    BOOL CrearImg();
    void Play() { if (m_pVoice) m_pVoice->Start(0, 0); }
    void Stop() { if (m_pVoice) m_pVoice->Stop(0, 0); }
    void SubmitChunk(int index);

    void decodeADPCMReset();                                // ADPCM state reset helper
    void decodeADPCM(void* outbuff, const void* inbuff, int channels);

    // fields (original offsets)
    int   m_raw;            // +0x04
    int   m_size;           // +0x08
    int   m_no;             // +0x0c
    int   m_channel;        // +0x10
    int   m_sample;         // +0x14
    int   m_loop;           // +0x18
    int   m_nazoLow;        // +0x1c
    int   m_nazoHigh;       // +0x20
    int   m_nani2;          // +0x24
    int   m_sps;            // +0x28
    int   m_nani1;          // +0x2c
    int   m_bps;            // +0x30
    WAVEFORMATEX m_wavefmt; // +0x34
    char  m_filename[256];  // +0x46
    IXAudio2SourceVoice* m_pVoice; // XAudio2 source voice
    HANDLE m_hEvent;              // +0x14c
    HANDLE m_hThread;             // +0x150
    int    m_next;                // +0x154
    int    m_buffersize;          // +0x158
    int    m_sampleperwrite;      // +0x15c
    char*  m_pChunkBuf[2];        // CPU PCM chunk buffers (m_buffersize / 2 each)
    int    m_abort;               // +0x164
    int    m_preR, m_prepreR, m_preL, m_prepreL; // +0x168..+0x174 (ADPCM state)
    WaveVoiceCallback m_callback; // OnBufferEnd -> SetEvent(m_hEvent)
};

