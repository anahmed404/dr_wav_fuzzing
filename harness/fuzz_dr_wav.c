#include <stdlib.h>
#include <stdint.h>

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size){

    drwav wav;

    // parameters passed: 
    // pWav: pointer to a struct dr wav fills automatically
    // data: the actual .wav file data
    // size: size of data
    // NULL: use standard C allocator instead of custom malloc/realloc/...
    if(!drwav_init_memory_with_metadata(&wav, data, size, 0, NULL)){
        return 0;
    }

    // parameters:
    // pWav
    // framesToRead: number of frames to read based on 
    // how many channels there are to not overflow the output
    // bufferOut: output buffer that stores the decoded audio
    drwav_uint16 numberOfChannels = wav.channels;
    drwav_uint64 framesToRead = 0;
    if (numberOfChannels>0 && numberOfChannels<=1024){
        framesToRead = 1024 / numberOfChannels;
    }

    drwav_int16 bufferOut16[1024];
    for(int i=0; i<64 && framesToRead>0; i++){
        if(drwav_read_pcm_frames_s16(&wav, framesToRead, bufferOut16)==0)
            break;
    } 
    drwav_seek_to_pcm_frame(&wav, 0);

    // testing reading sequentially
    drwav wavSeq;
    if(drwav_init_memory_with_metadata(&wavSeq, data, size, DRWAV_SEQUENTIAL, NULL)){
        
        drwav_uint64 framesToReadSeq = 0;
        if (wavSeq.channels>0 && wavSeq.channels<=1024){
            framesToReadSeq = 1024 / wavSeq.channels;
        }
        drwav_read_pcm_frames_s16(&wavSeq, framesToReadSeq, bufferOut16);
        drwav_uninit(&wavSeq);
    }

    // testing the shortcut function that does everything for us

    // if (wav.channels>0 && wav.totalPCMFrameCount <= 65536/wav.channels) {
    //     unsigned int channelsOut = 0, sampleRateOut = 0;
    //     drwav_uint64 totalFramesOut = 0;
    //     drwav_int16 *pShortcut = drwav_open_memory_and_read_pcm_frames_s16(data, size, &channelsOut, &sampleRateOut, &totalFramesOut, NULL);
    //     drwav_free(pShortcut, NULL);
    // }  


    // return to normal testing
    float bufferOutFloat[1024];    
    drwav_read_pcm_frames_f32(&wav, framesToRead, bufferOutFloat);
    drwav_seek_to_pcm_frame(&wav, 0);
    
    drwav_int32 bufferOut32[1024];
    drwav_read_pcm_frames_s32(&wav, framesToRead, bufferOut32);
    drwav_seek_to_pcm_frame(&wav, 0);
    
    drwav_uint8 bufferOutRaw[4096];
    drwav_read_raw(&wav, sizeof(bufferOutRaw), bufferOutRaw);
    drwav_seek_to_pcm_frame(&wav, 0);

    drwav_uint64 bufferOutNative[1024];
    drwav_uint32 nativeBytesPerFrame = ((wav.bitsPerSample & 0x7) == 0)
        ? ((drwav_uint32)wav.bitsPerSample * wav.channels) >> 3
        : wav.fmt.blockAlign;
    drwav_uint64 nativeFramesToRead = 0;
    if (nativeBytesPerFrame > 0 && nativeBytesPerFrame <= sizeof(bufferOutNative)) {
        nativeFramesToRead = sizeof(bufferOutNative) / nativeBytesPerFrame;
    }
    drwav_uint64 framesRead = drwav_read_pcm_frames(&wav, nativeFramesToRead, bufferOutNative);
    
    // writing to a new file:

    // 1. defining the format of data to be written
    drwav_data_format format;
    format.container = wav.container;
    format.format = wav.translatedFormatTag;
    format.channels = wav.channels;
    format.sampleRate = wav.sampleRate;
    format.bitsPerSample = wav.bitsPerSample;

    // 2. generating the output file
    drwav wavOut;
    drwav wavVerify;
    void* pOutData = NULL;
    size_t outSize = 0;
    
    if(drwav_init_memory_write(&wavOut, &pOutData, &outSize, &format, NULL)){
        drwav_uint64 writeBytesPerFrame = ((drwav_uint64)format.channels * format.bitsPerSample + 7) / 8;
        drwav_uint64 framesToWrite = framesRead;
        if (writeBytesPerFrame == 0) {
            framesToWrite = 0;
        } else if (framesToWrite > sizeof(bufferOutNative) / writeBytesPerFrame) {
            framesToWrite = sizeof(bufferOutNative) / writeBytesPerFrame;
        }
        drwav_write_pcm_frames(&wavOut, framesToWrite, bufferOutNative);
        drwav_uninit(&wavOut);

        // testing rereading data we just wrote
        if(pOutData!=NULL && drwav_init_memory(&wavVerify, pOutData, outSize, NULL)){
            drwav_uninit(&wavVerify);
        }

        drwav_free(pOutData, NULL);
    }


    // testing taking ownership of metadata
    drwav_metadata *pMeta = drwav_take_ownership_of_metadata(&wav);

    drwav_uninit(&wav);
    drwav_free(pMeta, NULL);

    return 0;
}