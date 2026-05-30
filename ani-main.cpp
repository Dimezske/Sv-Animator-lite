#include "raylib.h"
#include "raymath.h"
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstring>

// ============================================================
// Simple JSON helpers (optional, unused in minimal version)
// ============================================================

static std::string jsonStr(const std::string& s) {
    return "\"" + s + "\"";
}

static std::string jsonF(float f) {
    std::ostringstream o;
    o << f;
    return o.str();
}

// ============================================================
// Animation Data
// ============================================================

struct Clip {
    int row = 0;          // sprite sheet row
    int frames = 1;       // number of frames in animation
    float stepTime = 0.1f;
};

struct SpriteSheet {
    Texture2D texture{};
    float frameW = 64;
    float frameH = 64;
    std::string path;

    bool load(const std::string& p, float fw, float fh) {
        if (!FileExists(p.c_str())) return false;

        texture = LoadTexture(p.c_str());
        frameW = fw;
        frameH = fh;
        path = p;

        return true;
    }

    void unload() {
        if (texture.id) UnloadTexture(texture);
        texture = {};
    }

    bool valid() const {
        return texture.id != 0;
    }
};

// ============================================================
// Direction + Movement
// ============================================================

enum Direction { RIGHT, LEFT, UP, DOWN };
enum Movement  { IDLE, WALK };

// ============================================================
// Scene Object
// ============================================================

struct PlacedSprite {
    SpriteSheet sheet;
    Vector2 pos{0, 0};
    std::string name;
};

// ============================================================
// Animator (simplified)
// ============================================================

struct Animator {
    Direction dir = RIGHT;
    Movement move = IDLE;

    int frame = 0;
    float timer = 0.0f;

    Clip clips[2] = {
        {0, 2, 0.4f},   // IDLE
        {1, 6, 0.12f}   // WALK
    };

    void update(float dt) {
        Clip& c = clips[move];

        timer += dt;

        if (timer >= c.stepTime) {
            timer = 0.0f;
            frame = (frame + 1) % c.frames;
        }
    }

    Rectangle getFrameUV(const SpriteSheet& s) const {
        const Clip& c = clips[move];

        float u = frame * s.frameW;
        float v = c.row * s.frameH;

        // simple direction override (no safety checks, no flipping tricks)
        if (dir == UP)    v = 2 * s.frameH;
        if (dir == DOWN)  v = 3 * s.frameH;

        return {
            u,
            v,
            s.frameW,
            s.frameH
        };
    }
};

// ─── UI state ─────────────────────────────────────────────────────────────────
struct UIState {
    // ============================================================
    // Input fields (left panel)
    // ============================================================
    char path[256] = "images/xplayer.png";
    char name[64]  = "sprite";
    char fw[16]    = "64";
    char fh[16]    = "64";

    int activeField = -1; // which textbox is being edited

    // ============================================================
    // Sprite storage
    // ============================================================
    std::vector<PlacedSprite> palette;
    std::vector<PlacedSprite> scene;

    int selectedPalette = -1;
    int selectedScene   = -1;

    // ============================================================
    // Drag state (single unified drag system)
    // ============================================================
    bool dragging = false;
    int dragIndex = -1;
    Vector2 dragOffset{0, 0};
    Vector2 dragPos{0, 0};

    // ============================================================
    // Status message
    // ============================================================
    std::string status;
    float statusTimer = 0.0f;

    void setStatus(const std::string& msg) {
        status = msg;
        statusTimer = 3.0f;
    }
};

// ─── JSON save/load ────────────────────────────────────────────────────────────
static void writeClip(std::ofstream& f, const Clip& c, bool comma) {
    f << "    { \"row\": " << c.row
      << ", \"frames\": " << c.frames
      << ", \"step_time\": " << jsonF(c.step_time)
      << " }";

    if (comma) f << ",";
    f << "\n";
}

static void writeSprite(std::ofstream& f, const PlacedSprite& sp, bool comma) {
    f << "    {"
      << " \"name\": " << jsonStr(sp.name)
      << ", \"path\": " << jsonStr(sp.sheet.path)
      << ", \"fw\": "   << jsonF(sp.sheet.frame_width)
      << ", \"fh\": "   << jsonF(sp.sheet.frame_height)
      << ", \"x\": "    << jsonF(sp.position.x)
      << ", \"y\": "    << jsonF(sp.position.y)
      << " }";

    if (comma) f << ",";
    f << "\n";
}

void saveJSON(const UIState& ui, const Animator& anim, const std::string& path) {
    std::ofstream f(path);
    if (!f) return;

    f << "{\n";

    // ------------------------------------------------------------
    // Animator
    // ------------------------------------------------------------
    f << "  \"direction\": " << (int)anim.direction << ",\n";
    f << "  \"movement\": "  << (int)anim.movement  << ",\n";

    // ------------------------------------------------------------
    // Clips
    // ------------------------------------------------------------
    f << "  \"clips\": [\n";
    for (int i = 0; i < 2; i++) {
        writeClip(f, anim.clips[i], i < 1);
    }
    f << "  ],\n";

    // ------------------------------------------------------------
    // Scene
    // ------------------------------------------------------------
    f << "  \"scene\": [\n";
    for (size_t i = 0; i < ui.scene.size(); i++) {
        writeSprite(f, ui.scene[i], i + 1 < ui.scene.size());
    }
    f << "  ]\n";

    f << "}\n";
}

// Minimal JSON field extractor (no external deps)
static std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\n");
    if (start == std::string::npos) return "";

    size_t end = s.find_last_not_of(" \t\n");
    return s.substr(start, end - start + 1);
}

static std::string extractField(const std::string& json, const std::string& key) {
    std::string k = "\"" + key + "\"";

    size_t pos = json.find(k);
    if (pos == std::string::npos) return "";

    pos = json.find(':', pos);
    if (pos == std::string::npos) return "";

    pos++; // move past ':'

    // skip whitespace
    while (pos < json.size() && isspace(json[pos])) {
        pos++;
    }

    if (pos >= json.size()) return "";

    // quoted string
    if (json[pos] == '"') {
        pos++;
        size_t end = json.find('"', pos);
        if (end == std::string::npos) return "";
        return json.substr(pos, end - pos);
    }

    // number / raw value
    size_t end = pos;
    while (end < json.size() &&
           json[end] != ',' &&
           json[end] != '}' &&
           json[end] != '\n') {
        end++;
    }

    return trim(json.substr(pos, end - pos));
}

static std::vector<std::string> extractObjects(
    const std::string& json,
    const std::string& arrayKey
) {
    std::vector<std::string> result;

    std::string key = "\"" + arrayKey + "\"";

    size_t pos = json.find(key);
    if (pos == std::string::npos) return result;

    pos = json.find('[', pos);
    if (pos == std::string::npos) return result;

    int depth = 0;
    std::string current;

    for (size_t i = pos + 1; i < json.size(); i++) {
        char c = json[i];

        if (c == '{') {
            depth++;
            current += c;
        }
        else if (c == '}') {
            depth--;
            current += c;

            if (depth == 0 && !current.empty()) {
                result.push_back(current);
                current.clear();
            }
        }
        else if (depth > 0) {
            current += c;
        }
        else if (c == ']') {
            break;
        }
    }

    return result;
}


static int toInt(const std::string& s, int def) {
    if (s.empty()) return def;
    return std::stoi(s);
}

static float toFloat(const std::string& s, float def) {
    if (s.empty()) return def;
    return std::stof(s);
}

bool loadJSON(UIState& ui, Animator& anim, const std::string& filepath) {
    std::ifstream f(filepath);
    if (!f) return false;

    std::string json(
        (std::istreambuf_iterator<char>(f)),
        std::istreambuf_iterator<char>()
    );

    // ============================================================
    // Animator state
    // ============================================================

    anim.direction = (Direction)toInt(
        extractField(json, "direction"), 0
    );

    anim.movement = (Movement)toInt(
        extractField(json, "movement"), 0
    );

    // ============================================================
    // Clips
    // ============================================================

    auto clips = extractObjects(json, "clips");

    for (size_t i = 0; i < clips.size() && i < 2; i++) {
        auto& c = anim.clips[i];

        c.row = toInt(
            extractField(clips[i], "row"), 0
        );

        c.frames = toInt(
            extractField(clips[i], "frames"), 1
        );

        c.step_time = toFloat(
            extractField(clips[i], "step_time"), 0.4f
        );
    }

    // ============================================================
    // Scene rebuild
    // ============================================================

    ui.scene.clear();

    for (auto& obj : extractObjects(json, "scene")) {
        PlacedSprite sp;

        sp.name = extractField(obj, "name");

        std::string path = extractField(obj, "path");

        float fw = toFloat(extractField(obj, "fw"), 64.0f);
        float fh = toFloat(extractField(obj, "fh"), 64.0f);

        sp.position.x = toFloat(extractField(obj, "x"), 0.0f);
        sp.position.y = toFloat(extractField(obj, "y"), 0.0f);

        if (sp.sheet.load(path, fw, fh)) {
            ui.scene.push_back(sp);
        }
    }

    return true;
}

// ─── Drawing helpers ───────────────────────────────────────────────────────────
static void drawTextBox(Rectangle r, const char* text, bool active, Color border) {
    DrawRectangleRec(r, Color{30,30,30,255});
    DrawRectangleLinesEx(r, 1.0f, border);

    DrawText(text, (int)r.x + 6, (int)r.y + 6, 14, WHITE);

    if (active) {
        int tw = MeasureText(text, 14);

        bool blink = ((int)(GetTime() * 2) % 2) == 0;
        if (blink) {
            DrawText("|", (int)r.x + 6 + tw, (int)r.y + 6, 14, WHITE);
        }
    }
}

static bool button(Rectangle r, const char* label, Color bg, Color fg) {
    Vector2 mouse = GetMousePosition();
    bool hover = CheckCollisionPointRec(mouse, r);

    Color fill = hover ? ColorBrightness(bg, 0.2f) : bg;
    Color border = ColorBrightness(bg, -0.2f);

    DrawRectangleRec(r, fill);
    DrawRectangleLinesEx(r, 1.0f, border);

    int textWidth = MeasureText(label, 14);

    int textX = (int)(r.x + (r.width - textWidth) * 0.5f);
    int textY = (int)(r.y + (r.height - 14) * 0.5f);

    DrawText(label, textX, textY, 14, fg);

    return hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

static void drawSpriteCell(const PlacedSprite& sp, Rectangle cell, bool selected) {
    Color border = selected ? SKYBLUE : Color{60,60,60,255};

    DrawRectangleRec(cell, Color{40,40,40,255});
    DrawRectangleLinesEx(cell, 1.0f, border);

    if (sp.sheet.valid()) {
        const SpriteSheet& s = sp.sheet;

        Rectangle src = {
            0, 0,
            s.frame_width,
            s.frame_height
        };

        float scale = std::min(
            (cell.width - 8) / s.frame_width,
            (cell.height - 20) / s.frame_height
        );

        Rectangle dst = {
            cell.x + (cell.width - s.frame_width * scale) * 0.5f,
            cell.y + 4,
            s.frame_width * scale,
            s.frame_height * scale
        };

        DrawTexturePro(s.texture, src, dst, {0, 0}, 0, WHITE);
    }

    // label
    const char* name = sp.name.c_str();
    int textW = MeasureText(name, 10);

    DrawText(
        name,
        (int)(cell.x + (cell.width - textW) * 0.5f),
        (int)(cell.y + cell.height - 14),
        10,
        LIGHTGRAY
    );
}

// ─── Main ──────────────────────────────────────────────────────────────────────
int main(){
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    InitWindow(1100, 680, "SV Animator");
    SetTargetFPS(60);

    Animator anim;
    UIState  ui;

    // Create a placeholder checkerboard texture for demo
    Image img = GenImageChecked(128,128,16,16,PURPLE,DARKPURPLE);
    Texture2D demoTex = LoadTextureFromImage(img);
    UnloadImage(img);

    // Pre-load demo sprite if images exist
    if(FileExists("images/xplayer.png")){
        PlacedSprite ps;
        ps.name = "body";
        ps.sheet.load("images/xplayer.png",64,85);
        ps.position = {364,228};
        ui.scene.push_back(ps);
    }

    while(!WindowShouldClose()){
        float dt = GetFrameTime();
        anim.update(dt);
        if(ui.statusTimer>0) ui.statusTimer -= dt;

        int W = GetScreenWidth();
        int H = GetScreenHeight();

        // ── Layout regions ──────────────────────────────────────────────────
        int TOPBAR_H  = 36;
        int LEFTW     = 230;
        int RIGHTW    = 210;
        int STATUSBAR = 24;
        int SCENEW    = W - LEFTW - RIGHTW;
        int SCENEH    = H - TOPBAR_H - STATUSBAR;

        Rectangle topbar   = {0,0,(float)W,(float)TOPBAR_H};
        Rectangle leftPanel= {0,(float)TOPBAR_H,(float)LEFTW,(float)(H-TOPBAR_H-STATUSBAR)};
        Rectangle sceneRect= {(float)LEFTW,(float)TOPBAR_H,(float)SCENEW,(float)SCENEH};
        Rectangle rightPanel={(float)(W-RIGHTW),(float)TOPBAR_H,(float)RIGHTW,(float)(H-TOPBAR_H-STATUSBAR)};
        Rectangle statusBar= {0,(float)(H-STATUSBAR),(float)W,(float)STATUSBAR};

        Vector2 mouse = GetMousePosition();

        // ── Keyboard input for text fields ───────────────────────────────────
        char* activeBuf = nullptr;
        int   activeCap = 0;
        if(ui.editingField==0){ activeBuf=ui.pathBuf; activeCap=sizeof(ui.pathBuf); }
        else if(ui.editingField==1){ activeBuf=ui.nameBuf; activeCap=sizeof(ui.nameBuf); }
        else if(ui.editingField==2){ activeBuf=ui.fwBuf;   activeCap=sizeof(ui.fwBuf); }
        else if(ui.editingField==3){ activeBuf=ui.fhBuf;   activeCap=sizeof(ui.fhBuf); }

        if(activeBuf){
            int key = GetCharPressed();
            while(key>0){
                int len=strlen(activeBuf);
                if(len<activeCap-1){ activeBuf[len]=(char)key; activeBuf[len+1]='\0'; }
                key=GetCharPressed();
            }
            if(IsKeyPressed(KEY_BACKSPACE)){
                int len=strlen(activeBuf);
                if(len>0) activeBuf[len-1]='\0';
            }
            if(IsKeyPressed(KEY_ENTER)||IsKeyPressed(KEY_TAB))
                ui.editingField=(ui.editingField+1)%4;
        }

        // ── Click to focus fields / deselect ────────────────────────────────
        if(IsMouseButtonPressed(MOUSE_LEFT_BUTTON)){
            if(!CheckCollisionPointRec(mouse,leftPanel)&&
               !CheckCollisionPointRec(mouse,rightPanel))
                ui.editingField=-1;
        }

        // ── Scene drag ───────────────────────────────────────────────────────
        if(IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && CheckCollisionPointRec(mouse,sceneRect)
           && !ui.paletteDragging){
            ui.selectedScene = -1;
            for(int i=(int)ui.scene.size()-1;i>=0;i--){
                auto& sp = ui.scene[i];
                Rectangle sr={sp.position.x+sceneRect.x, sp.position.y+sceneRect.y,
                               sp.sheet.frame_width, sp.sheet.frame_height};
                if(CheckCollisionPointRec(mouse,sr)){
                    ui.selectedScene=i;
                    ui.dragging=true;
                    ui.dragOffset={mouse.x-sr.x, mouse.y-sr.y};
                    break;
                }
            }
        }
        if(ui.dragging && IsMouseButtonDown(MOUSE_LEFT_BUTTON)){
            if(ui.selectedScene>=0){
                ui.scene[ui.selectedScene].position = {
                    mouse.x - sceneRect.x - ui.dragOffset.x,
                    mouse.y - sceneRect.y - ui.dragOffset.y
                };
            }
        }
        if(IsMouseButtonReleased(MOUSE_LEFT_BUTTON)) ui.dragging=false;

        // WASD / arrow keys for animation
        if(IsKeyDown(KEY_RIGHT)||IsKeyDown(KEY_D)){ anim.movement=MOVE_WALK; anim.direction=DIR_RIGHT; }
        else if(IsKeyDown(KEY_LEFT)||IsKeyDown(KEY_A)){ anim.movement=MOVE_WALK; anim.direction=DIR_LEFT; }
        else if(IsKeyDown(KEY_UP)||IsKeyDown(KEY_W)){ anim.movement=MOVE_WALK; anim.direction=DIR_UP; }
        else if(IsKeyDown(KEY_DOWN)||IsKeyDown(KEY_S)){ anim.movement=MOVE_WALK; anim.direction=DIR_DOWN; }
        else anim.movement=MOVE_IDLE;

        // ── Draw ─────────────────────────────────────────────────────────────
        BeginDrawing();
        ClearBackground(Color{20,20,20,255});

        // ── Top bar ───────────────────────────────────────────────────────────
        DrawRectangleRec(topbar, Color{28,28,28,255});
        DrawLine(0,TOPBAR_H,W,TOPBAR_H,Color{50,50,50,255});
        DrawText("SV Animator", 10, 11, 16, RAYWHITE);

        if(button({(float)(W-220),6,100,24},"Load JSON",Color{50,60,80,255},RAYWHITE)){
            if(loadJSON(ui,anim,"animator.json"))
                ui.setStatus("Loaded animator.json");
            else ui.setStatus("Could not load animator.json");
        }
        if(button({(float)(W-112),6,106,24},"Save JSON",Color{30,100,60,255},RAYWHITE)){
            saveJSON(ui,anim,"animator.json");
            ui.setStatus("Saved to animator.json");
        }

        // ── Left panel ────────────────────────────────────────────────────────
        DrawRectangleRec(leftPanel, Color{26,26,26,255});
        DrawLine(LEFTW,TOPBAR_H,LEFTW,H,Color{50,50,50,255});

        int ly = TOPBAR_H+8;
        DrawText("ADD SPRITE", 8, ly, 11, Color{120,120,120,255}); ly+=18;

        // Field helpers
        auto fieldBox = [&](const char* label, char* buf, int fid, int& y){
            DrawText(label, 8, y, 11, Color{140,140,140,255}); y+=14;
            Rectangle r={4,(float)y,LEFTW-8.0f,22};
            bool active = ui.editingField==fid;
            if(IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && CheckCollisionPointRec(mouse,r))
                ui.editingField=fid;
            drawTextBox(r, buf, active, active?SKYBLUE:Color{55,55,55,255});
            y+=26;
        };

        fieldBox("Image path", ui.pathBuf, 0, ly);
        fieldBox("Name",       ui.nameBuf, 1, ly);

        // W / H side by side
        DrawText("Frame W",  8, ly, 11, Color{140,140,140,255});
        DrawText("Frame H", LEFTW/2+4, ly, 11, Color{140,140,140,255}); ly+=14;
        {
            Rectangle rw={4,(float)ly,LEFTW/2.0f-6,22};
            Rectangle rh={LEFTW/2.0f+2,(float)ly,LEFTW/2.0f-6,22};
            bool aw=ui.editingField==2, ah=ui.editingField==3;
            if(IsMouseButtonPressed(MOUSE_LEFT_BUTTON)&&CheckCollisionPointRec(mouse,rw)) ui.editingField=2;
            if(IsMouseButtonPressed(MOUSE_LEFT_BUTTON)&&CheckCollisionPointRec(mouse,rh)) ui.editingField=3;
            drawTextBox(rw,ui.fwBuf,aw,aw?SKYBLUE:Color{55,55,55,255});
            drawTextBox(rh,ui.fhBuf,ah,ah?SKYBLUE:Color{55,55,55,255});
            ly+=26;
        }

        if(button({4,(float)ly,LEFTW-8.0f,26},"+ Add to Sheet",Color{40,80,130,255},RAYWHITE)){
            if(FileExists(ui.pathBuf)){
                PlacedSprite ps;
                ps.name = ui.nameBuf;
                float fw = atof(ui.fwBuf); if(fw<=0) fw=64;
                float fh = atof(ui.fhBuf); if(fh<=0) fh=64;
                if(ps.sheet.load(ui.pathBuf,fw,fh)){
                    ui.sheets.push_back(ps);
                    ui.setStatus(std::string("Added: ")+ui.nameBuf);
                } else ui.setStatus("Failed to load texture");
            } else ui.setStatus("File not found");
        }
        ly+=34;

        DrawLine(0,ly,LEFTW,ly,Color{50,50,50,255}); ly+=6;
        DrawText("SHEET EXPLORER", 8, ly, 11, Color{120,120,120,255}); ly+=16;

        // Palette grid: 3 columns of 64x80 cells
        float cellW = (LEFTW-8)/3.0f;
        float cellH = 80;
        int deleteIndex = -1;
        for(int i=0;i<(int)ui.sheets.size();i++){
            int col = i%3, row2 = i/3;
            Rectangle cell={4+col*cellW, (float)ly+row2*cellH, cellW-2, cellH-2};

            // X button top-right corner
            Rectangle xBtn={cell.x+cell.width-14, cell.y+2, 12, 12};
            bool xHover = CheckCollisionPointRec(mouse, xBtn);

            if(IsMouseButtonPressed(MOUSE_LEFT_BUTTON)){
                if(xHover){
                    deleteIndex = i;
                } else if(CheckCollisionPointRec(mouse,cell)){
                    ui.selectedPalette = i;
                    ui.paletteDragging  = true;
                    ui.paletteDragIndex = i;
                    ui.paletteDragPos   = mouse;
                }
            }

            drawSpriteCell(ui.sheets[i], cell, ui.selectedPalette==i);

            // Draw X button on top
            DrawRectangleRec(xBtn, xHover ? Color{200,50,50,255} : Color{120,40,40,220});
            DrawText("x", (int)xBtn.x+3, (int)xBtn.y+1, 10, WHITE);
        }

        // Track palette drag ghost
        if(ui.paletteDragging && IsMouseButtonDown(MOUSE_LEFT_BUTTON)){
            ui.paletteDragPos = mouse;
        }
        if(ui.paletteDragging && IsMouseButtonReleased(MOUSE_LEFT_BUTTON)){
            // Dropped into scene
            if(CheckCollisionPointRec(mouse, sceneRect) && ui.paletteDragIndex >= 0){
                PlacedSprite ps = ui.sheets[ui.paletteDragIndex];
                ps.position = {mouse.x - sceneRect.x - ps.sheet.frame_width/2,
                               mouse.y - sceneRect.y - ps.sheet.frame_height/2};
                ui.scene.push_back(ps);
                ui.selectedScene = (int)ui.scene.size()-1;
            }
            ui.paletteDragging  = false;
            ui.paletteDragIndex = -1;
        }

        // Delete palette cell and its matching scene sprite
        if(deleteIndex >= 0){
            std::string deletedPath = ui.sheets[deleteIndex].sheet.path;
            ui.sheets[deleteIndex].sheet.unload();
            ui.sheets.erase(ui.sheets.begin()+deleteIndex);
            if(ui.selectedPalette >= (int)ui.sheets.size())
                ui.selectedPalette = (int)ui.sheets.size()-1;

            if(ui.selectedScene >= 0 && ui.selectedScene < (int)ui.scene.size()
               && ui.scene[ui.selectedScene].sheet.path == deletedPath){
                ui.scene[ui.selectedScene].sheet.unload();
                ui.scene.erase(ui.scene.begin()+ui.selectedScene);
                ui.selectedScene = -1;
            }
        }

        // ── Scene ─────────────────────────────────────────────────────────────
        // checkerboard bg
        DrawRectangleRec(sceneRect, Color{35,35,35,255});
        for(int y2=0;y2<SCENEH;y2+=16)
            for(int x2=0;x2<SCENEW;x2+=16)
                if((x2/16+y2/16)%2==0)
                    DrawRectangle(LEFTW+x2,TOPBAR_H+y2,16,16,Color{42,42,42,255});

        // Grid lines
        for(int x2=0;x2<SCENEW;x2+=64)
            DrawLine(LEFTW+x2,TOPBAR_H,LEFTW+x2,TOPBAR_H+SCENEH,Color{50,50,50,80});
        for(int y2=0;y2<SCENEH;y2+=64)
            DrawLine(LEFTW,TOPBAR_H+y2,LEFTW+SCENEW,TOPBAR_H+y2,Color{50,50,50,80});

        // Crosshair
        if(CheckCollisionPointRec(mouse,sceneRect)){
            DrawLine(LEFTW, (int)mouse.y, LEFTW+SCENEW, (int)mouse.y, Color{80,80,80,100});
            DrawLine((int)mouse.x, TOPBAR_H, (int)mouse.x, TOPBAR_H+SCENEH, Color{80,80,80,100});
            DrawText(TextFormat("x:%.0f y:%.0f", mouse.x-sceneRect.x, mouse.y-sceneRect.y),
                     (int)mouse.x+6,(int)mouse.y-18,11,Color{160,160,160,255});
        }

        // Draw scene sprites
        BeginScissorMode(LEFTW, TOPBAR_H, SCENEW, SCENEH);
        for(int i=0;i<(int)ui.scene.size();i++){
            auto& sp = ui.scene[i];
            if(!sp.sheet.valid()) continue;
            Vector2 drawPos = {sp.position.x+sceneRect.x, sp.position.y+sceneRect.y};
            Rectangle uv = anim.getFrameUV(sp.sheet);
            DrawTextureRec(sp.sheet.texture, uv, drawPos, WHITE);
            if(ui.selectedScene==i){
                DrawRectangleLines((int)drawPos.x,(int)drawPos.y,
                    (int)sp.sheet.frame_width,(int)sp.sheet.frame_height, SKYBLUE);
            }
        }
        EndScissorMode();

        // ── Right panel ───────────────────────────────────────────────────────
        DrawRectangleRec(rightPanel, Color{26,26,26,255});
        DrawLine(W-RIGHTW,TOPBAR_H,W-RIGHTW,H,Color{50,50,50,255});

        int ry = TOPBAR_H+8;
        DrawText("DIRECTION", W-RIGHTW+8, ry, 11, Color{120,120,120,255}); ry+=18;

        // 3x3 direction grid
        // actual mapping
        auto isDirBtn = [&](int r2,int c) -> bool { return (r2==0&&c==1)||(r2==1&&c==0)||(r2==1&&c==2)||(r2==2&&c==1); };
        Direction dirMap[3][3] = {
            {DIR_UP,  DIR_UP,   DIR_UP},
            {DIR_LEFT,DIR_RIGHT,DIR_RIGHT},
            {DIR_DOWN,DIR_DOWN, DIR_DOWN}
        };
        dirMap[0][1]=DIR_UP; dirMap[1][0]=DIR_LEFT; dirMap[1][2]=DIR_RIGHT; dirMap[2][1]=DIR_DOWN;

        float bsz = (RIGHTW-20)/3.0f;
        for(int r2=0;r2<3;r2++) for(int c=0;c<3;c++){
            Rectangle br={(float)(W-RIGHTW+8+c*bsz),(float)(ry+r2*bsz),bsz-3,bsz-3};
            if(!isDirBtn(r2,c)){
                DrawRectangleRec(br,Color{32,32,32,255});
                continue;
            }
            Direction d=dirMap[r2][c];
            bool isActive=(anim.direction==d);
            Color bg = isActive ? Color{30,100,180,255} : Color{50,50,50,255};
            const char* lbl = (r2==0&&c==1)?"^":(r2==1&&c==0)?"<":(r2==1&&c==2)?">":"v";
            if(button(br,lbl,bg,RAYWHITE)) anim.direction=d;
        }
        ry += (int)(bsz*3)+8;

        DrawLine(W-RIGHTW,ry,W,ry,Color{50,50,50,255}); ry+=6;
        DrawText("SELECTED SPRITE", W-RIGHTW+8, ry, 11, Color{120,120,120,255}); ry+=16;

        if(ui.selectedScene>=0 && ui.selectedScene<(int)ui.scene.size()){
            auto& sp = ui.scene[ui.selectedScene];
            DrawText(TextFormat("Name: %s",sp.name.c_str()),    W-RIGHTW+8,ry,13,LIGHTGRAY); ry+=18;
            DrawText(TextFormat("Path: %s",sp.sheet.path.c_str()),W-RIGHTW+8,ry,10,Color{120,120,120,255}); ry+=16;
            DrawText(TextFormat("Pos:  %.0f, %.0f",sp.position.x,sp.position.y),W-RIGHTW+8,ry,13,LIGHTGRAY); ry+=18;
            DrawText(TextFormat("Size: %.0f x %.0f",sp.sheet.frame_width,sp.sheet.frame_height),W-RIGHTW+8,ry,13,LIGHTGRAY); ry+=20;
            if(button({(float)(W-RIGHTW+8),(float)ry,(float)(RIGHTW-16),22},"Remove",Color{100,30,30,255},RAYWHITE)){
                ui.scene[ui.selectedScene].sheet.unload();
                ui.scene.erase(ui.scene.begin()+ui.selectedScene);
                ui.selectedScene=-1;
            }
            ry+=28;
        } else {
            DrawText("None selected",W-RIGHTW+8,ry,12,Color{80,80,80,255}); ry+=18;
        }

        DrawLine(W-RIGHTW,ry,W,ry,Color{50,50,50,255}); ry+=6;
        DrawText("CLIPS", W-RIGHTW+8, ry, 11, Color{120,120,120,255}); ry+=16;
        const char* clipNames[]={"IDLE","WALK"};
        for(int i=0;i<2;i++){
            bool active=(anim.movement==(Movement)i);
            Color bg=active?Color{30,100,60,255}:Color{40,40,40,255};
            DrawRectangle(W-RIGHTW+8,ry,RIGHTW-16,36,bg);
            DrawRectangleLines(W-RIGHTW+8,ry,RIGHTW-16,36,Color{60,60,60,255});
            DrawText(clipNames[i],W-RIGHTW+14,ry+4,13,active?GREEN:LIGHTGRAY);
            DrawText(TextFormat("row%d %dfr %.2fs",anim.clips[i].row,anim.clips[i].frames,anim.clips[i].step_time),
                     W-RIGHTW+14,ry+20,10,Color{120,120,120,255});
            ry+=42;
        }

        // ── Palette drag ghost ────────────────────────────────────────────────
        if(ui.paletteDragging && ui.paletteDragIndex >= 0
           && ui.paletteDragIndex < (int)ui.sheets.size()){
            auto& ps = ui.sheets[ui.paletteDragIndex];
            if(ps.sheet.valid()){
                Rectangle uv = anim.getFrameUV(ps.sheet);
                Vector2 ghostPos = {
                    ui.paletteDragPos.x - ps.sheet.frame_width/2,
                    ui.paletteDragPos.y - ps.sheet.frame_height/2
                };
                DrawTextureRec(ps.sheet.texture, uv, ghostPos, Color{255,255,255,160});
                DrawRectangleLines((int)ghostPos.x,(int)ghostPos.y,
                    (int)ps.sheet.frame_width,(int)ps.sheet.frame_height, SKYBLUE);
            }
        }

        // ── Status bar ────────────────────────────────────────────────────────
        DrawRectangleRec(statusBar, Color{22,22,22,255});
        DrawLine(0,H-STATUSBAR,W,H-STATUSBAR,Color{50,50,50,255});
        if(ui.statusTimer>0)
            DrawText(ui.statusMsg.c_str(), 8, H-STATUSBAR+5, 12, SKYBLUE);
        DrawText("Arrows/WASD: move | Drag from palette to scene | Save/Load JSON",
                 W/2-180, H-STATUSBAR+5, 11, Color{70,70,70,255});

        EndDrawing();
    }

    for(auto& sp : ui.scene)  sp.sheet.unload();
    for(auto& sp : ui.sheets) sp.sheet.unload();
    UnloadTexture(demoTex);
    CloseWindow();
    return 0;
}
