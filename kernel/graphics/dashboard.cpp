#include "kernel.hpp"
#include "font.hpp"

namespace screen {
namespace {
using Color = uint32_t;
constexpr Color bg = 0x080f19, card = 0x101d2c, grid = 0x203247;
constexpr Color ink = 0xeaf3ff, muted = 0x95aec7, cyan = 0x4ee8dc;
constexpr Color colors[] = {0x56c9ff, 0xb19bff, 0xffbc65};
constexpr const char* names[] = {"CPU A", "CPU B", "INPUT"};
constexpr const char* reasons[] = {"ROTATION", "WAKE-UP", "AGING", "LONGEST WAIT"};
limine_framebuffer* fb;
unsigned mode, cursor = 5, runs;
unsigned origin_x, origin_y;
Event samples[2][60];
unsigned counts[2][3], delays[2], peaks[2];
char history[64][79];
unsigned row, col;
bool escaped;
unsigned dirty;

void box(unsigned x, unsigned y, unsigned w, unsigned h, Color color) {
    if (!fb || x >= 1024 || y >= 768) return;
    if (x + w > 1024) w = 1024 - x;
    if (y + h > 768) h = 768 - y;
    auto* line = static_cast<volatile uint32_t*>(fb->address) +
                 (y + origin_y) * (fb->pitch / 4) + origin_x + x;
    for (unsigned i = 0; i < h; ++i) {
        for (unsigned j = 0; j < w; ++j) line[j] = color;
        line += fb->pitch / 4;
    }
}

void text(unsigned x, unsigned y, const char* s, Color color = ink, unsigned scale = 2) {
    for (; *s; ++s, x += 6 * scale) {
        auto* shape = glyph(*s);
        for (unsigned i = 0; i < 7; ++i)
            for (unsigned j = 0; j < 5; ++j)
                if (shape[i] & (16 >> j)) box(x+j*scale, y+i*scale, scale, scale, color);
    }
}
void num(unsigned x, unsigned y, Word value, Color color = ink, unsigned scale = 2) {
    char digits[22]{};
    unsigned pos = 21;
    do { digits[--pos] = '0' + value%10; value /= 10; } while (value);
    text(x, y, digits + pos, color, scale);
}
void header() {
    box(0,0,1024,768,bg);
    for (unsigned i=0; i<3; ++i) box(32+i*11, 25+i*5, 8, 30-i*5, cyan);
    text(81,30,"RUNQUEUE",ink,3);
    text(226,30,"64",cyan,3);
    const char* tabs[] = {"F1 TIMELINE","F2 COMPARE","F3 CONSOLE"};
    for (unsigned i=0; i<3; ++i) {
        unsigned x = 478 + 176*i;
        text(x,34,tabs[i],i == mode ? cyan : muted);
        if (i == mode) box(x,72,136,3,cyan);
    }
    box(32,75,960,1,grid);
}
void timeline(unsigned policy, unsigned y) {
    box(32,y,960,204,card);
    text(56,y+22,policy ? "ADAPTIVE" : "ROUND ROBIN",ink);
    text(720,y+22,"WAIT",muted);
    num(786,y+22,delays[policy],cyan);
    text(816,y+22,"TICKS",muted);
    text(906,y+22,"RUNS",muted);
    for (unsigned i=0; i<3; ++i) {
        unsigned line = y+60+i*38;
        box(56,line+3,6,19,colors[i]);
        text(78,line+6,names[i]);
        for (unsigned t=0; t<60; ++t) {
            bool selected = samples[policy][t].task == i;
            box(164+t*12,line,10,26,selected ? colors[i] : grid);
        }
        num(918,line+6,counts[policy][i],colors[i]);
    }
    for (unsigned t=0; t<60; t+=5) num(164+t*12,y+176,t,muted);
    unsigned x=164+cursor*12;
    box(x-1,y+51,12,4,ink);
    box(x-1,y+167,12,4,ink);
}
void detail() {
    auto e = samples[1][cursor];
    box(32,422,960,114,card);
    box(32,422,4,114,colors[e.task]);
    text(57,445,"TICK",muted); num(57,478,cursor,ink,4);
    text(190,445,"SELECTED",muted); text(190,483,names[e.task],colors[e.task],3);
    text(412,445,"REASON",muted); text(412,483,reasons[unsigned(e.reason)],ink,3);
    text(820,445,"WAIT",muted); num(820,483,e.waited,cyan,3);
    text(852,488,"TICKS",muted);
    text(34,572,"FRAME POOL",muted); text(378,572,"HEAP FREE",muted);
    text(710,572,"WORST CPU WAIT",muted);
    num(34,609,pages.remaining(),ink,4); text(237,621,"PAGES",muted);
    num(378,609,heap.available()/1024,ink,4); text(454,621,"KIB",muted);
    num(710,609,peaks[1],ink,4); text(753,621,"TICKS",muted);
}
void console() {
    if (!fb) return;
    box(32,108,960,536,card);
    unsigned used = row < 23 ? row : 23;
    for (unsigned j=0; j<used; ++j) {
        auto index = (row+64-used+j)%64;
        text(46,124+j*22,history[index],history[index][0]=='r' ? cyan : ink);
    }
    dirty = 0;
}
}

void log(char c) {
    if (c == 27) escaped = true;
    if (escaped) { if (c == 'm') escaped = false; return; }
    if (c == '\r') return;
    if (c == '\b') { if (col) history[row%64][--col]=0; return; }
    if (col == 78 || c == '\n') {
        ++row;
        col = 0;
        history[row%64][0] = 0;
        ++dirty;
    }
    if (c >= 32) {
        history[row%64][col++] = c;
        history[row%64][col] = 0;
    }
}

void init(limine_framebuffer* f) {
    if (!f || f->width < 1024 || f->height < 768 || f->bpp != 32 ||
        f->red_mask_shift != 16 || f->green_mask_shift != 8 || f->blue_mask_shift != 0 ||
        f->pitch < f->width * 4 || f->pitch % 4) {
        print("Serial console only\n");
        return;
    }
    fb = f;
    origin_x = (f->width - 1024)/2;
    origin_y = (f->height - 768)/2;
    print("Framebuffer ready | PS/2 input\n");
}
void record(bool policy, const Event* events) {
    ++runs;
    for (auto& value : counts[policy]) value = 0;
    delays[policy] = peaks[policy] = 0;
    for (unsigned i=0;i<60;++i) {
        auto e = events[i];
        samples[policy][i] = e;
        ++counts[policy][e.task];
        if (e.task == 2) delays[policy] += e.waited;
        else if (e.waited > peaks[policy]) peaks[policy] = e.waited;
    }
}
void prompt(const char* line, unsigned n) {
    if (!fb) return;
    if (mode == 2 && dirty) console();
    box(32,713,960,44,card);
    text(50,729,"RQ>",cyan);
    char buffer[64]{};
    for (unsigned i=0;i<n;++i) buffer[i] = line[i];
    text(100,729,buffer);
    box(100+n*12,727,9,18,cyan);
}
void view(unsigned next) {
    mode = next;
    if (!fb) return;
    header();
    if (mode == 2) console();
    else {
        text(32,113,mode ? "POLICY COMPARISON" : "DISPATCH TIMELINE",ink,4);
        text(718,106,"60 TICKS  /  100 HZ",muted);
        text(718,135,"CAPTURE",cyan); num(826,135,runs,cyan);
        timeline(mode == 0,190);
        if (mode == 1) {
            timeline(1,414);
            text(34,640,"WAIT = TOTAL INPUT DELAY ACROSS 15 ARRIVALS",muted);
        } else detail();
    }
    box(32,670,960,1,grid);
    text(34,684,"< >  INSPECT TICK",cyan);
    text(343,684,"F4  NEW CAPTURE",cyan);
    text(708,684,"TYPE HELP FOR COMMANDS",muted);
    prompt("",0);
}
void action(int key) {
    if (key <= 130) { view(key - 128); return; }
    if (key == 131) {
        event("Scheduler capture refreshed");
        experiment(false,false,true);
        experiment(true,false,true);
    } else cursor = (cursor + (key == 132 ? 59 : 1)) % 60;
    view(mode == 2 ? 0 : mode);
}
}
