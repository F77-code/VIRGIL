#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <limits>
namespace virgil {
inline bool validHz(double hz){return std::isfinite(hz)&&hz>=8000&&hz<=384000;}
inline int64_t frameAt(double seconds,double hz){
    if(!(seconds>=0)||!validHz(hz)||seconds*hz>=double(std::numeric_limits<int64_t>::max()))return -1;
    return std::llround(seconds*hz);
}
inline int64_t outputFrames(int frames,double sourceHz,double hostHz){
    if(frames<=0||!validHz(sourceHz)||!validHz(hostHz))return 0;
    return std::max<int64_t>(1,frameAt(double(frames)/sourceHz,hostHz));
}
inline double legacyAnchor(int64_t start,double rate){
    return start>=0&&validHz(rate)?double(start)/rate:-1.0;
}
struct Slice { int offset, count; int64_t local; };
// Signed pre-roll and half-open intervals. Never compute position + blockSize.
constexpr Slice overlap(int64_t position, int blockSize, int64_t start, int64_t length) {
    if (blockSize <= 0 || length <= 0 || start < 0 || position <= start - blockSize) return {};
    int skip = position < start ? int(start - position) : 0;
    auto local = position < start ? 0 : position - start;
    if (local >= length) return {};
    return {skip, int(std::min<int64_t>(blockSize - skip, length - local)), local};
}
}
