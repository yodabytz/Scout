// X-Face decoding uses James Ashton's compface probability and prediction tables.
// See prediction.inc for the original copyright notice.
#include "xface.h"

#include <array>
#include <vector>

namespace {
constexpr int width = 48;
struct Prediction {
    char interior[4096], interiorRow2[128], interiorRow1[4];
    char x2[512], x1[64], unusedEdge[256], right[1024];
    char x2Row2[32], x1Row2[8], unusedEdgeRow2[32], rightRow2[64];
    char x2Row1[2], x1Row1[1], unusedEdgeRow1[4], rightRow1[4];
};
constexpr Prediction prediction =
#include "prediction.inc"
;

struct Symbol { int range, offset; };
constexpr Symbol levels[4][3] = {
    {{1,255},{251,0},{4,251}}, {{1,255},{200,0},{55,200}},
    {{33,223},{159,0},{64,159}}, {{131,0},{0,0},{125,131}}
};
constexpr Symbol patterns[16] = {
    {0,0},{38,0},{38,38},{13,152},{38,76},{13,165},{13,178},{6,230},
    {38,114},{13,191},{13,204},{6,236},{13,217},{6,242},{5,248},{3,253}
};

class Decoder {
public:
    std::array<unsigned char,width*width> pixels{};
    // Least significant byte first. The caller bounds the base-94 input.
    std::vector<unsigned char> number;
    void multiplyAdd(int factor, int carry)
    {
        for (auto &byte : number) {
            carry += byte * factor;
            byte = static_cast<unsigned char>(carry);
            carry >>= 8;
        }
        while (carry) {
            number.push_back(static_cast<unsigned char>(carry));
            carry >>= 8;
        }
    }

    template<size_t N> int pop(const Symbol (&symbols)[N])
    {
        int value = 0;
        if (!number.empty()) {
            value = number.front();
            number.erase(number.begin());
        }
        for (size_t i=0; i<N; ++i) {
            const Symbol symbol = symbols[i];
            if (value >= symbol.offset && value < symbol.offset + symbol.range) {
                multiplyAdd(symbol.range,value-symbol.offset);
                return static_cast<int>(i);
            }
        }
        Q_UNREACHABLE(); // Each probability table partitions all 256 byte values.
    }

    void block(int x, int y, int size, int level, bool patterned = false)
    {
        if (!patterned) {
            const int kind = pop(levels[level]);
            if (kind == 2) return;
            patterned = kind == 0;
        }
        if (size == 2) {
            const int bits = pop(patterns);
            for (int i=0; i<4; ++i)
                pixels[(y+i/2)*width + x+i%2] = (bits>>i)&1;
            return;
        }
        const int half = size/2;
        for (int dy : {0,half})
            for (int dx : {0,half}) block(x+dx,y+dy,half,level+1,patterned);
    }
};

const char *predictionRow(int x, int y)
{
    if (x == 1) return y==1 ? prediction.x1Row1 : y==2 ? prediction.x1Row2 : prediction.x1;
    if (x == 2) return y==1 ? prediction.x2Row1 : y==2 ? prediction.x2Row2 : prediction.x2;
    if (x == width-1) return y==1 ? prediction.rightRow1 : y==2 ? prediction.rightRow2 : prediction.right;
    return y==1 ? prediction.interiorRow1 : y==2 ? prediction.interiorRow2 : prediction.interior;
}
}

QImage decodeXFace(const QByteArray &header)
{
    if (header.isEmpty() || header.size()>4096) return {};
    Decoder decoder;
    int digits = 0;
    for (unsigned char c : header) {
        if (c==' ' || c=='\t') continue;
        if (c<'!' || c>'~' || ++digits>720) return {};
        decoder.multiplyAdd(94,c-'!');
    }
    if (!digits) return {};
    for (int y=0; y<width; y+=16)
        for (int x=0; x<width; x+=16) decoder.block(x,y,16,0);
    if (!decoder.number.empty()) return {};

    QImage image(width,width,QImage::Format_Grayscale8);
    for (int y=0; y<width; ++y) {
        auto *line = image.scanLine(y);
        for (int x=0; x<width; ++x) {
            int context = 0;
            // compface's original predictor excludes column and row zero and
            // wraps column 48 on earlier rows. These bounds are format-defined.
            for (int col=x-2; col<=x+2; ++col)
                for (int row=y-2; row<=y; ++row)
                    if (row>0 && col>0 && col<=width && (row<y || col<x))
                        context = 2*context + decoder.pixels[row*width+col];
            auto &pixel = decoder.pixels[y*width+x];
            pixel ^= predictionRow(x,y)[context];
            line[x] = pixel ? 0 : 255;
        }
    }
    return image;
}
