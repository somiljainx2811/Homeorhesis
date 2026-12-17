// app.h - AppCore: all state of the simulator app and the methods that draw and drive it. The class is split
// over several .cpp files, one per area (like the Notes project):
//
//   app.cpp          frame loop, layout, input routing, simulation tick, commands, undo
//   canvas.cpp       the diagram canvas: nodes, edges, groups, message pulses, interaction
//   panes_chrome.cpp toolbar, status bar, toasts, context menu
//   panes_side.cpp   component palette (left) and inspector (right)
//   panes_dock.cpp   bottom dock: timeline, metrics, console
//   overlays.cpp     command palette, settings, projects, help, templates, welcome
//   project_io.cpp   save/load of projects, scenarios and settings; built-in templates

#ifndef HOMEORHESIS_APP_APP_H
#define HOMEORHESIS_APP_APP_H

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/model.h"
#include "app/stats.h"
#include "process/supervisor.h"
#include "sim/engine.h"
#include "sim/json.h"
#include "ui/kit.h"
#include "ui/theme.h"
#include "ui/ui_renderer.h"
#include "ui/widgets.h"

namespace homeorhesis {

struct Vec2 {
    float x = 0, y = 0;
};

enum class Tool { Select, Pan };
enum class DockTab { Timeline, Metrics, Threats, Terminal, Code, Console };
enum ThreatType { kThreatMitm, kThreatPartition, kThreatLatency, kThreatChaos, kThreatZone, kThreatTypeCount };
enum class Modal { None, Settings, Projects, Help, Templates, Export };
enum class DragKind { None, Node, Marquee, Pan, Connect, Group, Dock, PaletteItem, Minimap };

struct Command {
    std::string id, label, category, shortcut;
    Icon icon = Icon::Command;
    std::function<void()> run;
    std::function<bool()> enabled;  // optional: hidden when it returns false
};

struct Toast {
    std::string text;
    int kind = 0;  // 0 info, 1 success, 2 warning, 3 error
    float age = 0.0f;
    float life = 3.2f;
};

struct MenuItem {
    std::string label, hint;
    Icon icon = Icon::Command;
    bool has_icon = false;
    bool enabled = true;
    bool danger = false;
    bool separator = false;
    bool header = false;
    UiColor swatch{0, 0, 0, 0};  // optional colour dot
    std::function<void()> run;
};

struct ContextMenu {
    bool open = false;
    float x = 0, y = 0, opened_at = 0.0f;
    std::vector<MenuItem> items;
    AnimFloat t{0, 0, 22.0f};
};

struct ProjectFile {
    std::string path, name, kind;  // kind: "Project" | "Scenario" | "Other"
    long long mtime = 0;
    long long size = 0;
    int nodes = 0;
};

struct Fx {
    int node = 0;
    int kind = 0;  // 0 delivered, 1 failed, 2 crash, 3 restart
    float age = 0.0f;
};

struct EdgeGeo {
    int from = 0, to = 0;
    Vec2 p[4];                   // cubic bezier control points (screen space)
    Vec2 na, nb;                 // outward normals at both ends
    std::vector<Vec2> pts;       // polyline samples
    std::vector<float> cum;      // cumulative length along pts
    bool dashed = false;
};

struct Threat {
    int type = 0;
    std::string title;
    std::vector<int> ids;
    int a = -1, b = -1;
    double start_ms = 0, end_ms = 0;
    float param = 1.0f;
    double next_ms = 0;
    std::vector<int64_t> edge_keys;           // edges whose flags this threat set
    std::vector<std::pair<int, double>> restore;  // nodes to bring back (id, time)
};

struct PendingRetry {
    double at_ms = 0;
    int from = 0, to = 0;
    std::string label;
    sim::MsgMeta meta;
};

struct Breaker {
    int fails = 0;
    double open_until_ms = 0;
};

struct TermLine {
    std::string text;
    int kind = 0;  // 0 output, 1 input echo, 2 error, 3 success, 4 dim
};

// Multi-line text buffer behind the Code tab.
struct CodeDoc {
    std::vector<std::string> lines{std::string()};
    int cl = 0, cc = 0;  // caret line / byte column
    int al = 0, ac = 0;  // selection anchor
    float scroll_y = 0, scroll_x = 0;
    int lang = 0;        // 0 python, 1 node, 2 bash
    bool loaded = false, dirty = false;
    std::vector<std::vector<std::string>> undo;
    bool HasSel() const { return cl != al || cc != ac; }
    bool typing = false, reveal = false;
};

struct Drag {
    DragKind kind = DragKind::None;
    float sx = 0, sy = 0;        // screen position where the drag started
    float wx = 0, wy = 0;        // world position where it started
    int id = -1;                 // node / group / palette kind being dragged
    bool moved = false;
    bool pushed_undo = false;
    bool additive = false;       // marquee with Shift
    std::vector<std::pair<int, Vec2>> starts;  // node origins at drag start
    std::vector<int> base_sel;   // selection before a marquee started
    float pan_x0 = 0, pan_y0 = 0;
    float dock_h0 = 0;
};

class AppCore {
public:
    AppCore();
    ~AppCore();

    // Wired by main.cpp.
    std::function<std::string()> get_clipboard;
    std::function<void(const std::string&)> set_clipboard;
    std::function<void()> request_quit;

    // `path_arg` may be empty, a project file, or a folder.
    bool Init(const std::string& path_arg);
    void Shutdown();

    void RunFrame(UiRenderer& ui, const UiInput& in, float dt);
    void OnKey(int key, int action, int mods);
    void OnChar(unsigned int codepoint);
    void OnDrop(const std::vector<std::string>& paths);

    const theme::ThemeState& theme() const { return theme_; }
    // Window title for the current project ("name* - Homeorhesis").
    std::string WindowTitle() const;
    // For headless smoke tests / screenshots.
    void ApplyDebugScript(const std::string& script);

private:
    // ===== app.cpp ====================================================================================
    struct Layout {
        Rect toolbar, status, sidebar, inspector, dock, canvas;
    };
    void ComputeLayout(float w, float h, float dt);
    void TickSim(float dt);
    void ProcessSimEvents();
    void TickAnimations(float dt);
    void InitCommands();
    void RunCommand(const std::string& id);
    bool OverlayActive() const;
    void HandleGlobalKey(int key, int mods);
    void ToastMsg(const std::string& text, int kind = 0);

    // Undo / redo
    void PushUndo();
    void Undo();
    void Redo();
    void MarkDirty() { dirty_ = true; }

    // Model operations (all push undo themselves)
    int AddNodeAt(sim::NodeKind kind, float wx, float wy, bool select = true);
    void DeleteSelection();
    void DuplicateSelection();
    void GroupSelection();
    void UngroupSelection();
    void SelectAll();
    void ClearSelection();
    void SelectNode(int id, bool additive);
    bool IsSelected(int id) const { return std::find(sel_.begin(), sel_.end(), id) != sel_.end(); }
    void SendTestMessage(int node_id);
    void SendFromSelection();
    void ToggleCrash(int node_id);
    void CrashSelection();
    void StartCodeNode(int node_id);
    void StopCodeNode(int node_id);
    void SyncCodeNodeStatus();
    void ResetSimulation();
    void SetRunning(bool run);
    void AlignSelection(int mode);  // 0 left, 1 h-centre, 2 right, 3 top, 4 v-centre, 5 bottom, 6 distribute h, 7 distribute v
    void StartScenarioReplay();
    void TickScenarioReplay();

    // ===== behavior.cpp ===============================================================================
    // Message routing and the "what happens in a real system" layer on top of the engine.
    bool SendHop(int from, int to, const std::string& label, sim::MsgMeta meta, bool user = false, float extra_ms = 0.0f);
    int Dispatch(int node, const std::string& label, sim::MsgMeta meta, float extra_ms = 0.0f, bool user = false);
    void OnDelivered(const sim::SimEvent& e);
    void OnFailed(const sim::SimEvent& e);
    void TickTraffic();
    void TickAttackers(float virtual_dt_s);
    void TickThreats();
    void TickRetries();
    int LaunchThreat(int type, const std::vector<int>& ids, int a, int b, float duration_s, float param);
    void StopThreat(int idx);
    void ClearThreats();
    bool BreakerOpen(int from, int to);
    void LaunchAttackFrom(int attacker_id);  // starts / stops an Attacker node
    int EnsureAttacker(int target, sim::AttackType type);

    // ===== canvas.cpp =================================================================================
    void DrawCanvas(float dt);
    void CanvasInput(float dt);
    void ComputeEdgeGeometry();
    void DrawGrid();
    void DrawGroups();
    void DrawEdges();
    void DrawPulses();
    void DrawNodes();
    void DrawFx();
    void DrawCanvasOverlays();
    void DrawMinimap(const Rect& r);
    void DrawEmptyState();
    Vec2 ToScreen(float wx, float wy) const;
    Vec2 ToWorld(float sx, float sy) const;
    Rect NodeRect(const GraphNode& n) const;  // screen-space tile rect
    int HitNode(float sx, float sy) const;
    int HitPort(float sx, float sy, int* side) const;
    bool HitEdge(float sx, float sy, int* a, int* b) const;
    int HitGroupHeader(float sx, float sy) const;
    int HitGroupBody(float sx, float sy) const;
    Rect GroupRect(const NodeGroup& g) const;  // screen-space
    void FitView(bool animate = true, bool selection_only = false);
    void ZoomAt(float sx, float sy, float factor);
    void FocusNode(int id);
    void OpenCanvasMenu(float sx, float sy);
    void OpenNodeMenu(int id, float sx, float sy);
    void OpenEdgeMenu(int a, int b, float sx, float sy);
    void OpenQuickAdd(float sx, float sy, int connect_from);
    Vec2 SnapWorld(Vec2 w) const;
    Vec2 PointOnEdge(const EdgeGeo& e, float t) const;
    const EdgeGeo* FindEdgeGeo(int a, int b) const;

    // ===== panes_chrome.cpp ===========================================================================
    void DrawToolbar();
    void DrawStatusBar();
    void DrawToasts(float dt);
    void DrawContextMenu(float dt);
    void OpenMenu(float sx, float sy, std::vector<MenuItem> items);
    void CloseMenu() { menu_.open = false; }

    // ===== panes_side.cpp =============================================================================
    void DrawSidebar(float dt);
    void DrawInspector(float dt);
    void InspectNode(float x, float& y, float w, int id);
    void InspectMulti(float x, float& y, float w);
    void InspectEdge(float x, float& y, float w);
    void InspectGroup(float x, float& y, float w);
    void InspectOverview(float x, float& y, float w);
    void PanelHeader(const Rect& r, const std::string& title, Icon icon);

    // ===== panes_dock.cpp =============================================================================
    void DrawDock(float dt);
    void DrawTimeline(const Rect& r, float dt);
    void DrawMetrics(const Rect& r, float dt);
    void DrawConsole(const Rect& r, float dt);
    void DrawThreats(const Rect& r, float dt);
    void DrawTerminal(const Rect& r, float dt);
    void DrawCode(const Rect& r, float dt);
    // dock_tabs.cpp
    void TermPrint(const std::string& text, int kind = 0);
    void TermExec(const std::string& line);
    void TermPoll();
    int FindNodeByName(const std::string& name) const;
    int PickThreatTarget() const;
    void LaunchScenarioCard(int card);
    CodeDoc& CodeDocFor(int node);
    bool CodeSaveFile(int node, bool toast);
    void CodeLoadTemplate(int node, int lang);
    bool CodeKey(int key, int mods);
    void CodeChar(unsigned int cp);
    void RunCodeNode(int node);
    std::string ScriptsDir() const;
    // export.cpp - fmt: 0 PNG, 1 JPG, 2 SVG
    bool ExportDiagram(const std::string& path, int fmt, int scale, bool transparent, std::string* err);
    // home.cpp
    void DrawHome(float dt);
    void OpenHome();
    void CloseHome();
    void StatCard(const Rect& r, const std::string& title, const std::string& value, const std::string& unit,
                  const Series& series, UiColor color, bool bars = false);

    // ===== overlays.cpp ===============================================================================
    void DrawOverlays(float dt);
    void DrawPalette(float dt);
    void DrawModal(float dt);
    void DrawSettingsModal(const Rect& r);
    void DrawProjectsModal(const Rect& r);
    void DrawHelpModal(const Rect& r);
    void DrawTemplatesModal(const Rect& r);
    void DrawExportModal(const Rect& r);
    void OpenPalette();
    void ClosePalette();
    void OpenModal(Modal m);
    void CloseModal();
    std::vector<const Command*> FilterCommands(const std::string& q) const;
    void DrawDragGhost();

    // ===== project_io.cpp =============================================================================
    bool SaveProject(const std::string& path, std::string* err);
    bool LoadProjectFile(const std::string& path, std::string* err);
    bool NewProject();
    void LoadTemplate(int index);
    bool SaveScenario(const std::string& path, std::string* err);
    bool LoadScenarioFile(const std::string& path, std::string* err);
    void ScanProjects();
    void SaveSettings();
    void LoadSettings();
    std::string BuildProjectJson() const;
    bool ApplyProjectJson(const json::Value& root, std::string* err);
    void SetProjectPath(const std::string& path);
    void QuickSave();

    // ===== state ======================================================================================
    Kit k_;
    UiRenderer* ui_ = nullptr;
    const theme::Palette* pal_ = nullptr;
    UiInput raw_in_;
    float W_ = 0, H_ = 0;
    double now_ = 0.0;
    theme::ThemeState theme_;
    Layout L_;

    // Document
    Model m_;
    std::vector<Model> undo_, redo_;
    bool dirty_ = false;
    std::string project_path_, project_name_ = "Untitled";
    std::string projects_dir_;

    // Selection
    std::vector<int> sel_;
    int sel_edge_a_ = -1, sel_edge_b_ = -1;
    int sel_group_ = -1;

    // Simulation
    sim::SimEngine engine_;
    SimStats stats_;
    int speed_idx_ = 2;  // index into kSpeeds
    bool auto_forward_ = true;
    int auto_forward_last_id_ = 0;
    int last_event_id_ = 0;
    std::unordered_map<int, double> attack_accum_;
    std::vector<Threat> threats_;
    std::vector<PendingRetry> retries_;
    std::unordered_map<int64_t, Breaker> breakers_;
    float net_latency_scale_ = 1.0f;
    int req_counter_ = 0;
    bool wheel_zooms_ = false;  // plain mouse: wheel zooms; trackpad (default): scroll pans, Ctrl+scroll zooms
    struct ScenarioAction {
        double time_ms = 0.0;
        enum class Type { Send, Crash, Restart } type = Type::Send;
        int from_id = -1, to_id = -1;
        std::string label;
    };
    std::vector<ScenarioAction> scenario_queue_;
    size_t scenario_cursor_ = 0;
    bool scenario_playing_ = false;
    unsigned scenario_seed_ = 1;
    process::ProcessSupervisor supervisor_;
    int next_code_port_ = 5100;
    std::vector<Fx> fx_;
    std::unordered_map<int64_t, float> edge_flash_;

    // View
    AnimFloat pan_x_{0, 0, 18.0f}, pan_y_{0, 0, 18.0f}, zoom_{1, 1, 18.0f};
    Tool tool_ = Tool::Select;
    Drag drag_;
    std::vector<EdgeGeo> edge_geo_;
    int hover_node_ = -1;
    int hover_edge_a_ = -1, hover_edge_b_ = -1;
    int hover_group_ = -1;
    int hover_port_node_ = -1;
    int connect_target_ = -1;
    bool canvas_hot_ = false;  // mouse over the canvas and not over a floating control
    Rect canvas_controls_zoom_, canvas_controls_tools_, canvas_minimap_;
    bool fit_pending_ = true;
    int rename_node_ = -1, rename_group_ = -1;
    std::string rename_backup_;
    float marquee_x0_ = 0, marquee_y0_ = 0;

    // Panels
    bool show_sidebar_ = true, show_inspector_ = true, show_dock_ = true;
    AnimFloat sidebar_t_{1, 1, 16.0f}, inspector_t_{1, 1, 16.0f}, dock_t_{1, 1, 16.0f};
    float dock_h_ = 250.0f;
    DockTab dock_tab_ = DockTab::Timeline;
    int timeline_filter_ = 0;  // 0 all, 1 traffic, 2 faults
    widgets::ScrollState side_scroll_, insp_scroll_, timeline_scroll_, metrics_scroll_, console_scroll_;
    widgets::ScrollPanel side_panel_, insp_panel_, timeline_panel_, metrics_panel_, console_panel_;
    std::string side_search_;
    int pal_drag_kind_ = -1;

    // Terminal / code editor / threats tab
    std::vector<TermLine> term_lines_;
    std::string term_in_;
    std::vector<std::string> term_hist_;
    int term_hist_pos_ = -1;
    widgets::ScrollState term_scroll_, threats_scroll_;
    widgets::ScrollPanel term_panel_, threats_panel_;
    int term_proc_ = 0;
    size_t term_proc_seen_ = 0;
    int threat_duration_idx_ = 1;
    std::unordered_map<int, CodeDoc> code_docs_;
    bool code_focus_ = false;
    int code_node_ = -1;

    bool home_open_ = false;
    AnimFloat home_t_{0, 0, 14.0f};
    widgets::ScrollState home_scroll_;
    widgets::ScrollPanel home_panel_;
    std::vector<std::string> recent_;
    int export_fmt_ = 0, export_scale_ = 2;
    bool export_transparent_ = false;
    std::string export_path_;
    void AddRecent(const std::string& path);

    // Settings
    bool animations_ = true, shadows_ = true, snap_ = true, minimap_ = true, edge_labels_ = true;

    // Overlays
    Modal modal_ = Modal::None;
    AnimFloat modal_t_{0, 0, 20.0f};
    bool palette_open_ = false;
    AnimFloat palette_t_{0, 0, 22.0f};
    std::string palette_query_;
    int palette_sel_ = 0;
    widgets::ScrollState palette_scroll_;
    std::vector<Command> commands_;
    ContextMenu menu_;
    std::vector<Toast> toasts_;
    std::vector<ProjectFile> project_files_;
    std::string save_name_;
    widgets::ScrollState projects_scroll_;
    widgets::ScrollPanel projects_panel_, palette_panel_;
    int projects_sel_ = -1;
    std::string pending_connect_label_;
    int quick_add_from_ = -1;
    Vec2 quick_add_world_;

    // Code-node text fields live in the model (command, dir); the focused field edits them in place.
    float time_since_start_ = 0.0f;
    bool quit_confirm_ = false;
};

inline const float kSpeeds[] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f};
constexpr int kSpeedCount = 5;
constexpr float kNodeHalf = 38.0f;  // half the tile size in world units
constexpr float kGridWorld = 24.0f;

}  // namespace homeorhesis

#endif  // HOMEORHESIS_APP_APP_H
