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
    drwav_int16 bufferOut[1024];

    drwav_read_pcm_frames_s16(&wav, framesToRead, bufferOut);


    drwav_uninit(&wav);

    return 0;
}