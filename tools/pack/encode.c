// QOA on a pipe, for build.py: 16-bit frames in, one QOA file out.
//   encode <channels> <frames>
#define QOA_IMPLEMENTATION
#define QOA_NO_STDIO
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "../../third_party/qoa/qoa.h"

int main(int argc, char** argv) {
  if (argc != 3) return 2;
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  const unsigned ch = (unsigned)atoi(argv[1]), frames = (unsigned)atoi(argv[2]);
  short* pcm = malloc((size_t)ch * frames * 2);
  if (!pcm || fread(pcm, 2 * ch, frames, stdin) != frames) return 1;
  qoa_desc d = {0};
  d.channels = ch;
  d.samplerate = 48000;
  d.samples = frames;
  unsigned len = 0;
  void* out = qoa_encode(pcm, &d, &len);
  return out && fwrite(out, 1, len, stdout) == len ? 0 : 1;
}
