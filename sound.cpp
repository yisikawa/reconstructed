#include "palladium.h"
#include "sound.h"

IXAudio2*               g_pXAudio2 = NULL;
IXAudio2MasteringVoice* g_pMasterVoice = NULL;
BOOL                    g_bDSOK = FALSE;
static BOOL             g_bComInitialized = FALSE;

void WaveVoiceCallback::OnBufferEnd(void* pBufferContext)
{
    (void)pBufferContext;
    if (m_owner && m_owner->m_hEvent)
        SetEvent(m_owner->m_hEvent);
}

// =============================================================================
// Sound module (from old_src/Selenium.cpp, class-ified in Palladium )
// vtable layout: [0] deleting dtor, [1] InitPlayback,
// [2] FirstFill, [3] ReadData, [4] ThreadProc, [5] SaveWaveData
// =============================================================================

class WaveBufferADPCM : public WaveBuffer   // original vtable
{
public:
    int InitPlayback();
    int FirstFill();
    int ReadData(char* buffer);
    DWORD ThreadProc();
    int SaveWaveData(HANDLE hFile);
};

class WaveBufferPCM : public WaveBuffer     // original vtable
{
public:
    int InitPlayback();
    int FirstFill();
    int ReadData(char* buffer);
    DWORD ThreadProc();
    int SaveWaveData(HANDLE hFile);
};

static DWORD WINAPI WaveThreadProc(LPVOID lpParameter)
{
    HRESULT hrCom = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    DWORD result = ((WaveBuffer*)lpParameter)->ThreadProc();
    if (SUCCEEDED(hrCom)) CoUninitialize();
    return result;
}

WaveBuffer::WaveBuffer()
    : m_callback(this)
{
    m_raw = m_size = m_no = m_channel = m_sample = m_loop = 0;
    m_nazoLow = m_nazoHigh = m_nani2 = m_sps = m_nani1 = m_bps = 0;
    ZeroMemory(&m_wavefmt, sizeof(m_wavefmt));
    m_filename[0] = '\0';
    m_pVoice = NULL;
    m_hEvent = NULL;
    m_hThread = NULL;
    m_next = 0;
    m_buffersize = 0;
    m_sampleperwrite = 0;
    m_pChunkBuf[0] = m_pChunkBuf[1] = NULL;
    m_abort = 0;
    m_preR = m_prepreR = m_preL = m_prepreL = 0;
}

WaveBuffer::~WaveBuffer()
{
    CrearImg();
}

// XAudio2 initialization (old_src/Selenium.cpp InitSound)
BOOL InitSoundDS(HWND hwnd)
{
    UNREFERENCED_PARAMETER(hwnd);
    if (g_pXAudio2 == NULL) {
        g_bComInitialized = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)) ? TRUE : FALSE;
        if (FAILED(XAudio2Create(&g_pXAudio2, 0, XAUDIO2_DEFAULT_PROCESSOR))) {
            g_pXAudio2 = NULL;
            if (g_bComInitialized) { CoUninitialize(); g_bComInitialized = FALSE; }
            g_bDSOK = FALSE;
            return FALSE;
        }
        if (FAILED(g_pXAudio2->CreateMasteringVoice(&g_pMasterVoice))) {
            g_pMasterVoice = NULL;
            g_pXAudio2->Release();
            g_pXAudio2 = NULL;
            if (g_bComInitialized) { CoUninitialize(); g_bComInitialized = FALSE; }
            g_bDSOK = FALSE;
            return FALSE;
        }
        g_bDSOK = TRUE;
        return TRUE;
    }
    return g_bDSOK;
}

void CleanUpDS(void)
{
    if (g_pMasterVoice) { g_pMasterVoice->DestroyVoice(); g_pMasterVoice = NULL; }
    if (g_pXAudio2) { g_pXAudio2->Release(); g_pXAudio2 = NULL; }
    if (g_bComInitialized) { CoUninitialize(); g_bComInitialized = FALSE; }
    g_bDSOK = FALSE;
}

// (old_src CrearImg)
BOOL WaveBuffer::CrearImg()
{
    m_abort = 1;
    if (m_hThread && m_hEvent) {
        SetEvent(m_hEvent);
        if (WaitForSingleObject(m_hThread, 5000) == WAIT_TIMEOUT)
            TerminateThread(m_hThread, 0);
    }
    m_abort = 0;
    if (m_pVoice) {
        m_pVoice->Stop(0, 0);
        m_pVoice->FlushSourceBuffers();
        m_pVoice->DestroyVoice();
        m_pVoice = NULL;
    }
    for (int i = 0; i < 2; i++) {
        if (m_pChunkBuf[i]) { delete[] m_pChunkBuf[i]; m_pChunkBuf[i] = NULL; }
    }
    if (m_hEvent) { CloseHandle(m_hEvent); m_hEvent = NULL; }
    if (m_hThread) {
        CloseHandle(m_hThread);
        m_hThread = NULL;
    }
    m_size = 0;
    return TRUE;
}

// submit one CPU PCM chunk buffer (m_buffersize / 2 bytes) to XAudio2
void WaveBuffer::SubmitChunk(int index)
{
    if (!m_pVoice || !m_pChunkBuf[index]) return;
    XAUDIO2_BUFFER xb;
    ZeroMemory(&xb, sizeof(xb));
    xb.AudioBytes = (UINT32)(m_buffersize / 2);
    xb.pAudioData = (const BYTE*)m_pChunkBuf[index];
    xb.LoopCount = 0;
    m_pVoice->SubmitSourceBuffer(&xb, NULL);
}

// ADPCM state reset helper (old_src decodeADPCMReset). This is not the
// WaveBuffer deleting destructor; the original inlines this reset in
// FirstFill_ADPCM and SaveWaveData_ADPCM.
void WaveBuffer::decodeADPCMReset()
{
    m_preR = m_prepreR = m_preL = m_prepreL = 0;
}

static inline int ClampADPCMSample(long val)
{
    if (val > 0x7fff) return 0x7fff;
    if (val < -0x8000) return -0x8000;
    return (int)val;
}

// (old_src/Selenium.cpp decodeADPCM)
void WaveBuffer::decodeADPCM(void* outbuff, const void* inbuff, int channels)
{
    static const int Filter0[5] = { 0x0000, 0x00F0, 0x01CC, 0x0188, 0x01E8 };
    static const int Filter1[5] = { 0x0000, 0x0000, -0x00D0, -0x00DC, -0x00F0 };

    short* out = (short*)outbuff;
    const unsigned char* in = (const unsigned char*)inbuff;

    for (int j = 0; j < 8; j++) {
        unsigned char c = in[0x00];
        int Scale = 0x0C - (c & 0x0F);
        int Index = (c >> 4);
        if (Index < 5) {
            // right channel
            c = in[j + 1];
            int Val = (c & 0x0F);
            if (Val >= 8) Val -= 16;
            long tmp = ((long)Val << Scale) + ((long)m_preR * Filter0[Index] + (long)m_prepreR * Filter1[Index]) / 256;
            m_prepreR = m_preR;
            m_preR = ClampADPCMSample(tmp);
            out[j * 2 * channels + 0] = (short)m_preR;

            Val = (c >> 4);
            if (Val >= 8) Val -= 16;
            tmp = ((long)Val << Scale) + ((long)m_preR * Filter0[Index] + (long)m_prepreR * Filter1[Index]) / 256;
            m_prepreR = m_preR;
            m_preR = ClampADPCMSample(tmp);
            out[j * 2 * channels + channels] = (short)m_preR;

            if (channels == 2) {
                c = in[0x09];
                int ScaleL = 0x0C - (c & 0x0F);
                int IndexL = (c >> 4);
                c = in[j + 10];
                Val = (c & 0x0F);
                if (Val >= 8) Val -= 16;
                tmp = ((long)Val << ScaleL) + ((long)m_preL * Filter0[IndexL] + (long)m_prepreL * Filter1[IndexL]) / 256;
                m_prepreL = m_preL;
                m_preL = ClampADPCMSample(tmp);
                out[j * 4 + 1] = (short)m_preL;

                Val = (c >> 4);
                if (Val >= 8) Val -= 16;
                tmp = ((long)Val << ScaleL) + ((long)m_preL * Filter0[IndexL] + (long)m_prepreL * Filter1[IndexL]) / 256;
                m_prepreL = m_preL;
                m_preL = ClampADPCMSample(tmp);
                out[j * 4 + 3] = (short)m_preL;
            }
        }
    }
}

// parse 0x30-byte BGMStream/SeWave header and create XAudio2 source voice/thread
BOOL WaveBuffer::Init(LPCSTR filename, const char* header)
{
    if (lstrcmpA(header, "BGMStream") == 0) {
        m_raw      = *(const int*)(header + 0x0c);
        m_size     = *(const int*)(header + 0x10);
        m_no       = *(const int*)(header + 0x14);
        m_sample   = *(const int*)(header + 0x18);
        m_loop     = *(const int*)(header + 0x1c);
        m_nazoLow  = *(const int*)(header + 0x20);
        m_nazoHigh = *(const int*)(header + 0x24);
        m_sps      = *(const int*)(header + 0x28);
        m_nani1    = (int)(signed char)header[0x2c];
        m_nani2    = (int)(signed char)header[0x2d];
        m_channel  = (int)(signed char)header[0x2e];
        m_bps      = (int)(signed char)header[0x2f];
    } else if (lstrcmpA(header, "SeWave") == 0) {
        m_size     = *(const int*)(header + 0x08);
        m_raw      = *(const int*)(header + 0x0c);
        m_no       = *(const int*)(header + 0x10);
        m_sample   = *(const int*)(header + 0x14);
        m_loop     = *(const int*)(header + 0x18);
        m_nazoLow  = *(const int*)(header + 0x1c);
        m_nazoHigh = *(const int*)(header + 0x20);
        m_sps      = *(const int*)(header + 0x24);
        m_nani1    = 0x7f;
        m_channel  = (int)(signed char)header[0x2a];
        m_nani2    = (int)(signed char)header[0x2b];
        m_bps      = (int)(signed char)header[0x2c];
    } else {
        return FALSE;
    }

    lstrcpyA(m_filename, filename);

    m_wavefmt.wFormatTag      = WAVE_FORMAT_PCM;
    m_wavefmt.nChannels       = (WORD)m_channel;
    m_wavefmt.nSamplesPerSec  = (DWORD)((m_nazoLow + m_nazoHigh) & 0x7fffffff);
    m_wavefmt.wBitsPerSample  = 16;
    m_wavefmt.nBlockAlign     = (WORD)((m_channel * 16) / 8);
    m_wavefmt.nAvgBytesPerSec = m_wavefmt.nSamplesPerSec * m_wavefmt.nBlockAlign;
    m_wavefmt.cbSize          = 0;

    InitPlayback();

    m_next = 0;
    m_abort = 0;

    if (!g_pXAudio2) return FALSE;

    m_pChunkBuf[0] = new char[m_buffersize / 2];
    m_pChunkBuf[1] = new char[m_buffersize / 2];

    m_hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);

    if (FAILED(g_pXAudio2->CreateSourceVoice(&m_pVoice, &m_wavefmt, 0,
                                             XAUDIO2_DEFAULT_FREQ_RATIO, &m_callback))) {
        m_pVoice = NULL;
        return FALSE;
    }

    FirstFill();
    ResetEvent(m_hEvent);
    DWORD tid = 0;
    m_hThread = CreateThread(NULL, 0, WaveThreadProc, this, 0, &tid);
    return TRUE;
}

// locate sound\win\se\seNNN\seNNNNNN.spw (tries sound5..sound0)
BOOL LoadSe(DWORD no, LPSTR filename)
{
    for (int i = 5; i >= 0; --i) {
        CHAR fname[256];
        if (i == 0)
            wsprintfA(fname, "%ssound\\win\\se\\se%03d\\se%06d.spw", g_ffxiDir, no / 1000, no);
        else
            wsprintfA(fname, "%ssound%d\\win\\se\\se%03d\\se%06d.spw", g_ffxiDir, i, no / 1000, no);
        HANDLE hFile = CreateFileA(fname, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            CloseHandle(hFile);
            lstrcpyA(filename, fname);
            return TRUE;
        }
    }
    return FALSE;
}

// (old_src/Selenium.cpp ImgLoad)
WaveBuffer* ImgLoad(LPCSTR fname)
{
    HANDLE hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return NULL;
    DWORD dwSize = GetFileSize(hFile, NULL);
    if (dwSize < 0x31) {
        CloseHandle(hFile);
        return NULL;
    }
    char header[0x30];
    DWORD read = 0;
    ReadFile(hFile, header, 0x30, &read, NULL);
    CloseHandle(hFile);

    int raw = *(int*)(header + 0x0c);
    WaveBuffer* obj = NULL;
    if (raw == 0)      obj = new WaveBufferADPCM();
    else if (raw == 1) obj = new WaveBufferPCM();
    else               return NULL;

    if (!obj->Init(fname, header)) {
        delete obj;
        return NULL;
    }
    return obj;
}

// -----------------------------------------------------------------------------
// ADPCM wave buffer virtual methods
// -----------------------------------------------------------------------------
int WaveBufferADPCM::InitPlayback()
{
    m_buffersize = (int)(unsigned short)m_wavefmt.nBlockAlign << 15;
    m_sampleperwrite = 0x400;
    return 1;
}

int WaveBufferADPCM::ReadData(char* buffer)
{
    HANDLE hFile = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;

    int channels = (int)m_wavefmt.nChannels;
    DWORD read = 0;
    int readed = 0;

    SetFilePointer(hFile, 0x30 + channels * m_next * 9, NULL, FILE_BEGIN);
    if (m_next + m_sampleperwrite < m_sample) {
        ReadFile(hFile, buffer, channels * m_sampleperwrite * 9, &read, NULL);
        m_next += m_sampleperwrite;
        readed = m_sampleperwrite;
    } else {
        int readsample = m_sample - m_next;
        if (readsample > 0)
            ReadFile(hFile, buffer, channels * readsample * 9, &read, NULL);
        readed = readsample;
        m_next += readed;
        if (m_loop >= 0) {
            while (readed < m_sampleperwrite) {
                m_next = m_loop;
                readsample = m_sampleperwrite - readed;
                if (m_loop + readsample > m_sample) readsample = m_sample - m_loop;
                SetFilePointer(hFile, 0x30 + channels * m_next * 9, NULL, FILE_BEGIN);
                ReadFile(hFile, buffer + readed * 9 * channels, 9 * readsample * channels, &read, NULL);
                readed += readsample;
                m_next += readsample;
            }
        }
    }
    CloseHandle(hFile);
    return readed;
}

int WaveBufferADPCM::FirstFill()
{
    char* buffer = new char[655360];
    int readed = ReadData(buffer);
    if (m_pVoice && m_pChunkBuf[0]) {
        short* dat = (short*)m_pChunkBuf[0];
        for (int i = 0; i < m_sampleperwrite; i++) {
            if (i < readed)
                decodeADPCM(&dat[i * 16 * m_wavefmt.nChannels],
                            &buffer[i * 9 * m_wavefmt.nChannels], m_wavefmt.nChannels);
            else
                ZeroMemory(&dat[i * 16 * m_wavefmt.nChannels], 32 * m_wavefmt.nChannels);
        }
        SubmitChunk(0);
    }
    delete[] buffer;
    return 1;
}

DWORD WaveBufferADPCM::ThreadProc()
{
    char* buffer = new char[368640];
    int idle = 0;
    int flg = 1;
    WaitForSingleObject(m_hEvent, INFINITE);
    if (m_abort) { delete[] buffer; return 0; }

    while (true) {
        ResetEvent(m_hEvent);
        int readed = ReadData(buffer);

        short* dat = (short*)m_pChunkBuf[flg];
        for (int i = 0; i < m_sampleperwrite; i++) {
            if (i < readed)
                decodeADPCM(&dat[i * 16 * m_wavefmt.nChannels],
                            &buffer[i * 9 * m_wavefmt.nChannels], m_wavefmt.nChannels);
            else
                ZeroMemory(&dat[i * 16 * m_wavefmt.nChannels], 32 * m_wavefmt.nChannels);
        }
        SubmitChunk(flg);

        flg = !flg;
        if (readed == 0) {
            if (5 < idle) { delete[] buffer; return 0; }
            if (idle == 2 && m_pVoice) m_pVoice->Stop(0, 0);
            idle++;
        }

        WaitForSingleObject(m_hEvent, INFINITE);
        if (m_abort) break;
    }
    delete[] buffer;
    return 0;
}

int WaveBufferADPCM::SaveWaveData(HANDLE hFile)
{
    HANDLE hFile2 = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile2 == INVALID_HANDLE_VALUE) return 0;
    SetFilePointer(hFile2, 0x30, NULL, FILE_BEGIN);

    DWORD written = 0;
    DWORD outSize = (DWORD)m_wavefmt.nBlockAlign * m_sample * 0x10;
    WriteFile(hFile, &outSize, 4, &written, NULL);

    DWORD bytesPerWrite = (DWORD)m_wavefmt.nChannels << 5;
    decodeADPCMReset();
    int channels = (int)m_wavefmt.nChannels;
    int blocks = (m_size - 0x30) / (channels * 9);
    for (int i = 0; i < blocks; i++) {
        unsigned char inbuf[32];
        short outbuf[64];
        DWORD read = 0;
        ReadFile(hFile2, inbuf, channels * 9, &read, NULL);
        decodeADPCM(outbuf, inbuf, channels);
        WriteFile(hFile, outbuf, bytesPerWrite, &written, NULL);
    }
    CloseHandle(hFile2);
    return 1;
}

// -----------------------------------------------------------------------------
// PCM wave buffer virtual methods
// -----------------------------------------------------------------------------
int WaveBufferPCM::InitPlayback()
{
    m_buffersize = (int)(unsigned short)m_wavefmt.nBlockAlign << 16;
    m_sampleperwrite = 0x8000;
    return 1;
}

int WaveBufferPCM::ReadData(char* buffer)
{
    HANDLE hFile = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;

    int blockAlign = (int)m_wavefmt.nBlockAlign;
    DWORD read = 0;
    int readed = 0;

    SetFilePointer(hFile, 0x30 + blockAlign * m_next, NULL, FILE_BEGIN);
    if (m_next + m_sampleperwrite < m_sample) {
        ReadFile(hFile, buffer, blockAlign * m_sampleperwrite, &read, NULL);
        m_next += m_sampleperwrite;
        readed = m_sampleperwrite;
    } else {
        int readsample = m_sample - m_next;
        if (readsample > 0)
            ReadFile(hFile, buffer, blockAlign * readsample, &read, NULL);
        readed = readsample;
        m_next += readed;
        if (m_loop >= 0) {
            while (readed < m_sampleperwrite) {
                m_next = m_loop;
                readsample = m_sampleperwrite - readed;
                if (m_loop + readsample > m_sample) readsample = m_sample - m_loop;
                SetFilePointer(hFile, 0x30 + blockAlign * m_next, NULL, FILE_BEGIN);
                ReadFile(hFile, buffer + readed * blockAlign, readsample * blockAlign, &read, NULL);
                readed += readsample;
                m_next += readsample;
            }
        }
    }
    CloseHandle(hFile);
    return readed;
}

int WaveBufferPCM::FirstFill()
{
    char* buffer = new char[655360];
    int readed = ReadData(buffer);
    if (m_pVoice && m_pChunkBuf[0]) {
        char* dat = m_pChunkBuf[0];
        if (readed > 0)
            CopyMemory(dat, buffer, readed * m_wavefmt.nBlockAlign);
        if (m_sampleperwrite > readed)
            ZeroMemory(dat + readed * m_wavefmt.nBlockAlign,
                       (m_sampleperwrite - readed) * m_wavefmt.nBlockAlign);
        SubmitChunk(0);
    }
    delete[] buffer;
    return 1;
}

DWORD WaveBufferPCM::ThreadProc()
{
    char* buffer = new char[368640];
    int idle = 0;
    int flg = 1;
    WaitForSingleObject(m_hEvent, INFINITE);
    if (m_abort) { delete[] buffer; return 0; }

    while (true) {
        ResetEvent(m_hEvent);
        int readed = ReadData(buffer);

        char* dat = m_pChunkBuf[flg];
        if (readed > 0)
            CopyMemory(dat, buffer, readed * m_wavefmt.nBlockAlign);
        if (m_sampleperwrite > readed)
            ZeroMemory(dat + readed * m_wavefmt.nBlockAlign,
                       (m_sampleperwrite - readed) * m_wavefmt.nBlockAlign);
        SubmitChunk(flg);

        flg = !flg;
        if (readed == 0) {
            if (5 < idle) { delete[] buffer; return 0; }
            if (idle == 2 && m_pVoice) m_pVoice->Stop(0, 0);
            idle++;
        }

        WaitForSingleObject(m_hEvent, INFINITE);
        if (m_abort) break;
    }
    delete[] buffer;
    return 0;
}

int WaveBufferPCM::SaveWaveData(HANDLE hFile)
{
    HANDLE hFile2 = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile2 == INVALID_HANDLE_VALUE) return 0;
    SetFilePointer(hFile2, 0x30, NULL, FILE_BEGIN);

    DWORD written = 0;
    DWORD outSize = (DWORD)m_wavefmt.nBlockAlign * m_sample;
    WriteFile(hFile, &outSize, 4, &written, NULL);
    BYTE* buf = new BYTE[outSize];
    ReadFile(hFile2, buf, outSize, &written, NULL);
    WriteFile(hFile, buf, outSize, &written, NULL);
    delete[] buf;
    CloseHandle(hFile2);
    return 1;
}

// load sound .spw for the sound element
SoundElement::SoundElement()
    : chunk(NULL), curTime(0), maxTime(0), field0c(0), file(NULL),
      soundNo(0), started(0)
{
}

SoundElement::~SoundElement()
{
}

BOOL InitSoundElement(SoundElement* s, BYTE* chunk)
{
    if (!s || !chunk) return FALSE;
    s->chunk = chunk;
    s->curTime = 0;
    DWORD no = 0;
    memcpy(&no, chunk + 0x18, sizeof(no));
    s->soundNo = no;
    char fname[256];
    if (LoadSe(no, fname)) {
        s->wave.reset(ImgLoad(fname));
    }
    return TRUE;
}

// find chunk type 0x3d and init sound element
BOOL ParseSoundElement(SoundElement* s, FFXIFile* file, int id)
{
    if (!s || !file || !file->pdat || file->dwSize < 32) return FALSE;
    DWORD flags = 0;
    memcpy(&flags, file->pdat + 4, sizeof(flags));
    if (((flags & 0x7f) != 1) || (((flags >> 7) & 0x7ffff) == 0) ||
        (((flags >> 7) & 0x7ffff) * 16u > (size_t)file->dwSize)) return FALSE;
    DATHEAD* chunk = file->FindChunk((DWORD)id, 0x3d);
    if (!chunk) return FALSE;
    ChunkView view = GetChunkView((const BYTE*)chunk, file);
    if (!view.IsValid() || !ChunkInRange(view, 0x18, 4)) return FALSE;
    s->file = file;
    return InitSoundElement(s, (BYTE*)chunk);
}

void SpawnSoundElement(Effect* e, int maxTime, int id)
{
    if (!e || e->sounds.size() >= MAX_EFFECT_CHILDREN) return;
    SoundElement* s = new SoundElement();
    s->maxTime = maxTime;
    e->sounds.push_back(s);
    ParseSoundElement(s, e->file, id);
}
