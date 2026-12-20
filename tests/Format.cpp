#include <cstdio>
#include <cstring>

// Report only the container signature. Never log the input path or audio bytes.
int wmain(int argc, wchar_t** argv){
    if(argc!=2){
        puts("Usage: VIRGIL-Format.exe <path>");
        return 2;
    }
    auto* f=_wfopen(argv[1],L"rb");
    if(!f){puts("Cannot open input");return 1;}
    char data[12]{};
    const auto n=std::fread(data,1,sizeof data,f);
    std::fclose(f);
    if(n>=4&&!std::memcmp(data,"OggS",4)){puts("Ogg");return 0;}
    if(n==12&&!std::memcmp(data,"RIFF",4)&&!std::memcmp(data+8,"WAVE",4)){
        puts("RIFF/WAVE");return 0;
    }
    puts("Unknown container");
    return 1;
}
