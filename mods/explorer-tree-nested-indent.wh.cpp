// ==WindhawkMod==
// @id              explorer-tree-nested-indent
// @name            Explorer Tree Nested Indent
// @description     Sets a custom horizontal indent width (in spaces) and vertical guide lines for nested folders
// @version         1.5.0
// @author          Ivan Holik
// @include         *
// @compilerOptions -lcomctl32 -lgdi32
// ==/WindhawkMod==

// ==WindhawkModSettings==
/*
- indentSpaces: 12
  $name: Indent width (spaces)
  $description: Horizontal offset per nesting level measured in space characters of the folder tree font (4-20)
- showLines: true
  $name: Show vertical indent lines
  $description: Draw vertical guide lines for nested folder levels
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <unordered_set>
#include <unordered_map>
#include <string>
#include <cstdint>

// ============================================================================
// Константы и структуры данных
// ============================================================================

constexpr int kMaxTreeDepth = 64;
constexpr UINT_PTR kTreeSubclassId = 1; // [РЕФАКТОРИНГ] Именованная константа вместо магического числа 1
constexpr UINT_PTR kParentSubclassId = 2; // [РЕФАКТОРИНГ] Именованная константа вместо магического числа 2

struct TreeIndentMetrics {
    int defaultIndentPx = 0;
    int customIndentPx = 0;
};

struct PaintCycleCache {
    HWND hTree = nullptr;
    UINT dpi = 96;
    TreeIndentMetrics indent = {};
    COLORREF lineColor = RGB(214, 214, 214);
    RECT rcClient = {};
    int scrollX = 0;
    bool hasClientRect = false;
};

// ============================================================================
// Глобальное и потоковое состояние + оригиналы хуков
// ============================================================================

int g_indentSpaces = 12;
bool g_showLines = true;
std::unordered_set<HWND> g_subclassedTrees;
std::unordered_set<HWND> g_subclassedParents;
std::unordered_map<UINT64, int> g_cachedSpaceIndent;

thread_local int g_paintingShiftX = 0;
thread_local bool g_hasActiveMouseOrigX = false;
thread_local int g_activeMouseOrigX = 0;
thread_local PaintCycleCache g_paintCache = {};

using SendMessageW_t = decltype(&SendMessageW);
SendMessageW_t SendMessageW_Original;

using CreateWindowExW_t = decltype(&CreateWindowExW);
CreateWindowExW_t CreateWindowExW_Original;

using GdiAlphaBlend_t = BOOL (WINAPI *)(
    HDC hdcDest,
    int xoriginDest,
    int yoriginDest,
    int wDest,
    int hDest,
    HDC hdcSrc,
    int xoriginSrc,
    int yoriginSrc,
    int wSrc,
    int hSrc,
    BLENDFUNCTION ftn);
GdiAlphaBlend_t GdiAlphaBlend_Original;

// ============================================================================
// Чистые расчётные функции (без побочных эффектов Win32)
// ============================================================================

int CalcFallbackDefaultIndentPx(UINT dpi) {
    return MulDiv(20, dpi, 96);
}

int CalcFallbackSpaceWidthPx(int indentSpaces, UINT dpi) {
    return MulDiv(indentSpaces * 10, dpi, 30);
}

int CalcItemExtraShiftX(int level, int defaultIndentPx, int customIndentPx) {
    int delta = customIndentPx - defaultIndentPx;
    if (delta == 0 || level <= 0) {
        return 0;
    }
    return level * delta;
}

int CalcGuideLineX(int ancestorIndex, int defaultIndentPx, int customIndentPx, bool hasButtonRect, int buttonLeft) {
    int baseOffset = defaultIndentPx / 2;
    if (hasButtonRect) {
        int delta = customIndentPx - defaultIndentPx;
        return buttonLeft + baseOffset + ancestorIndex * delta;
    }
    return ancestorIndex * customIndentPx + baseOffset;
}

bool ShouldCompensatePinIconX(int xoriginDest, int wDest, int clientRight, int scrollX, UINT dpi) {
    if (clientRight <= 0) {
        return false;
    }
    int viewRight = clientRight + scrollX;
    int distFromRight = viewRight - (xoriginDest + wDest);
    int minMargin = -MulDiv(4, dpi, 96);
    int maxMargin = MulDiv(14, dpi, 96);
    return (xoriginDest > scrollX + clientRight / 2 &&
            distFromRight >= minMargin && distFromRight <= maxMargin);
}

COLORREF CalcGuideLineColor(COLORREF bkColor) {
    int r = GetRValue(bkColor);
    int g = GetGValue(bkColor);
    int b = GetBValue(bkColor);
    int luminance = (r * 299 + g * 587 + b * 114) / 1000;
    return (luminance < 128) ? RGB(65, 65, 68) : RGB(214, 214, 214);
}

// ============================================================================
// Вспомогательные запросы Win32 / TreeView
// ============================================================================

UINT GetWindowDpi(HWND hWnd) {
    UINT dpi = GetDpiForWindow(hWnd);
    return (dpi != 0) ? dpi : 96;
}

bool HasWindowClass(HWND hWnd, const wchar_t* expectedClass) {
    if (!hWnd) {
        return false;
    }
    wchar_t className[64];
    return GetClassNameW(hWnd, className, ARRAYSIZE(className)) &&
           wcscmp(className, expectedClass) == 0;
}

bool IsNamespaceTreeControl(HWND hWnd) {
    return HasWindowClass(hWnd, L"NamespaceTreeControl");
}

bool IsNavigationTreeView(HWND hWnd) {
    return HasWindowClass(hWnd, L"SysTreeView32") &&
           IsNamespaceTreeControl(GetParent(hWnd));
}

HTREEITEM GetParentTreeItem(HWND hTree, HTREEITEM hItem) {
    return reinterpret_cast<HTREEITEM>(
        SendMessageW_Original(hTree, TVM_GETNEXTITEM, TVGN_PARENT, reinterpret_cast<LPARAM>(hItem)));
}

bool IsHiddenRootItem(HWND hTree, HTREEITEM hItem) {
    if (!hItem) {
        return false;
    }
    if (GetParentTreeItem(hTree, hItem) != nullptr) {
        return false;
    }
    RECT rc = {};
    *reinterpret_cast<HTREEITEM*>(&rc) = hItem;
    LRESULT res = SendMessageW_Original(hTree, TVM_GETITEMRECT, FALSE, reinterpret_cast<LPARAM>(&rc));
    return (!res || rc.bottom <= rc.top);
}

int CollectVisibleAncestors(HWND hTree, HTREEITEM hItem, HTREEITEM* outAncestors, int maxAncestors) {
    int count = 0;
    HTREEITEM hCurr = hItem;
    while (hCurr && count < maxAncestors) {
        hCurr = GetParentTreeItem(hTree, hCurr);
        if (hCurr && !IsHiddenRootItem(hTree, hCurr)) {
            if (outAncestors) {
                outAncestors[count] = hCurr;
            }
            count++;
        }
    }
    return count;
}

int GetItemLevel(HWND hTree, HTREEITEM hItem) {
    return CollectVisibleAncestors(hTree, hItem, nullptr, kMaxTreeDepth);
}

HTREEITEM HitTestItemAtY(HWND hTree, int y) {
    TVHITTESTINFO probe = {};
    probe.pt = { 1, y };
    return reinterpret_cast<HTREEITEM>(
        SendMessageW_Original(hTree, TVM_HITTEST, 0, reinterpret_cast<LPARAM>(&probe)));
}

// ============================================================================
// Метрики дерева и кэш цикла отрисовки WM_PAINT
// ============================================================================

int QueryDefaultIndent(HWND hTree, UINT dpi) {
    int indent = static_cast<int>(SendMessageW_Original(hTree, TVM_GETINDENT, 0, 0));
    if (indent <= 0) {
        indent = CalcFallbackDefaultIndentPx(dpi);
    }
    return indent;
}

int QueryIndentWidthPx(HWND hTree, UINT dpi) {
    if (g_indentSpaces <= 0) {
        return 0;
    }

    HFONT hFont = reinterpret_cast<HFONT>(SendMessageW_Original(hTree, WM_GETFONT, 0, 0));
    UINT64 cacheKey = (static_cast<UINT64>(reinterpret_cast<uintptr_t>(hFont)) << 16) ^ static_cast<UINT64>(dpi);

    auto it = g_cachedSpaceIndent.find(cacheKey);
    if (it != g_cachedSpaceIndent.end()) {
        return it->second;
    }

    int widthPx = 0;
    HDC hdc = GetDC(hTree);
    if (hdc) {
        HFONT hUseFont = hFont ? hFont : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        HGDIOBJ hOldFont = SelectObject(hdc, hUseFont);

        std::wstring spaces(static_cast<size_t>(g_indentSpaces), L' ');
        SIZE sz = {};
        if (GetTextExtentPoint32W(hdc, spaces.c_str(), g_indentSpaces, &sz)) {
            widthPx = static_cast<int>(sz.cx);
        }

        SelectObject(hdc, hOldFont);
        ReleaseDC(hTree, hdc);
    }

    if (widthPx <= 0) {
        widthPx = CalcFallbackSpaceWidthPx(g_indentSpaces, dpi);
    }

    g_cachedSpaceIndent[cacheKey] = widthPx;
    return widthPx;
}

TreeIndentMetrics QueryTreeIndentMetrics(HWND hTree, UINT dpi) {
    TreeIndentMetrics metrics = {};
    metrics.defaultIndentPx = QueryDefaultIndent(hTree, dpi);
    metrics.customIndentPx = QueryIndentWidthPx(hTree, dpi);
    return metrics;
}

TreeIndentMetrics GetTreeIndentMetrics(HWND hTree) {
    if (g_paintCache.hTree == hTree) {
        return g_paintCache.indent;
    }
    return QueryTreeIndentMetrics(hTree, GetWindowDpi(hTree));
}

COLORREF QueryIndentLineColor(HWND hTree) {
    COLORREF bkColor = TreeView_GetBkColor(hTree);
    if (bkColor == CLR_NONE) {
        bkColor = GetSysColor(COLOR_WINDOW);
    }
    return CalcGuideLineColor(bkColor);
}

COLORREF GetIndentLineColor(HWND hTree) {
    if (g_paintCache.hTree == hTree) {
        return g_paintCache.lineColor;
    }
    return QueryIndentLineColor(hTree);
}

PaintCycleCache BuildPaintCycleCache(HWND hTree) {
    PaintCycleCache cache = {};
    cache.hTree = hTree;
    cache.dpi = GetWindowDpi(hTree);
    cache.indent = QueryTreeIndentMetrics(hTree, cache.dpi);
    cache.lineColor = QueryIndentLineColor(hTree);
    cache.hasClientRect = (GetClientRect(hTree, &cache.rcClient) != FALSE && cache.rcClient.right > 0);
    if (cache.hasClientRect) {
        cache.scrollX = GetScrollPos(hTree, SB_HORZ);
    }
    return cache;
}

int GetExtraShiftForItem(HWND hTree, HTREEITEM hItem) {
    if (!hItem) {
        return 0;
    }
    TreeIndentMetrics metrics = GetTreeIndentMetrics(hTree);
    if (metrics.customIndentPx == metrics.defaultIndentPx) {
        return 0;
    }
    return CalcItemExtraShiftX(GetItemLevel(hTree, hItem), metrics.defaultIndentPx, metrics.customIndentPx);
}

int GetExtraShiftAtY(HWND hTree, int y) {
    return GetExtraShiftForItem(hTree, HitTestItemAtY(hTree, y));
}

// ============================================================================
// Отрисовка вертикальных направляющих линий
// ============================================================================

void DrawIndentLines(HWND hTree, HDC hdc, HTREEITEM hItem, const RECT& rcRow) {
    if (!g_showLines || !hItem || rcRow.bottom <= rcRow.top) {
        return;
    }

    HTREEITEM ancestors[kMaxTreeDepth];
    int level = CollectVisibleAncestors(hTree, hItem, ancestors, kMaxTreeDepth);

    if (level <= 0) {
        return;
    }

    TreeIndentMetrics metrics = GetTreeIndentMetrics(hTree);

    COLORREF lineColor = GetIndentLineColor(hTree);
    HBRUSH hBrush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    COLORREF prevColor = SetDCBrushColor(hdc, lineColor);

    for (int k = 0; k < level; ++k) {
        HTREEITEM hAncestor = ancestors[level - 1 - k];

        RECT rcButton = {};
        TVGETITEMPARTRECTINFO partInfo = { hAncestor, &rcButton, TVGIPR_BUTTON };
        bool hasButtonRect = SendMessageW_Original(
            hTree, TVM_GETITEMPARTRECT, 0, reinterpret_cast<LPARAM>(&partInfo)) != 0;

        int lineX = CalcGuideLineX(k, metrics.defaultIndentPx, metrics.customIndentPx, hasButtonRect, rcButton.left);
        RECT rcLine = { lineX, rcRow.top, lineX + 1, rcRow.bottom };
        FillRect(hdc, &rcLine, hBrush);
    }

    SetDCBrushColor(hdc, prevColor);
}

void RestorePaintingViewportShift(HDC hdc, RECT* pItemRect = nullptr) {
    if (g_paintingShiftX != 0) {
        OffsetViewportOrgEx(hdc, -g_paintingShiftX, 0, nullptr);
        if (pItemRect) {
            pItemRect->left += g_paintingShiftX;
        }
        g_paintingShiftX = 0;
    }
}

// ============================================================================
// Сабклассинг и обработка сообщений дерева и родителя
// ============================================================================

LRESULT HandleNavigationTreeCustomDraw(
    HWND hParent,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam,
    LPNMTVCUSTOMDRAW pTvcd) {
    HWND hTree = pTvcd->nmcd.hdr.hwndFrom;
    DWORD stage = pTvcd->nmcd.dwDrawStage;

    switch (stage) {
        case CDDS_PREPAINT: {
            RestorePaintingViewportShift(pTvcd->nmcd.hdc);
            LRESULT res = DefSubclassProc(hParent, uMsg, wParam, lParam);
            return res | CDRF_NOTIFYITEMDRAW;
        }
        case CDDS_ITEMPREPAINT: {
            RestorePaintingViewportShift(pTvcd->nmcd.hdc);

            HTREEITEM hItem = reinterpret_cast<HTREEITEM>(pTvcd->nmcd.dwItemSpec);
            int dx = GetExtraShiftForItem(hTree, hItem);

            LRESULT res = DefSubclassProc(hParent, uMsg, wParam, lParam);

            if (dx != 0) {
                OffsetViewportOrgEx(pTvcd->nmcd.hdc, dx, 0, nullptr);
                pTvcd->nmcd.rc.left -= dx;
                g_paintingShiftX = dx;
            }

            return res | CDRF_NOTIFYPOSTPAINT;
        }
        case CDDS_ITEMPOSTPAINT: {
            RestorePaintingViewportShift(pTvcd->nmcd.hdc, &pTvcd->nmcd.rc);
            HTREEITEM hItem = reinterpret_cast<HTREEITEM>(pTvcd->nmcd.dwItemSpec);

            DrawIndentLines(hTree, pTvcd->nmcd.hdc, hItem, pTvcd->nmcd.rc);
            return DefSubclassProc(hParent, uMsg, wParam, lParam);
        }
        case CDDS_POSTPAINT: {
            RestorePaintingViewportShift(pTvcd->nmcd.hdc);
            return DefSubclassProc(hParent, uMsg, wParam, lParam);
        }
        default:
            return DefSubclassProc(hParent, uMsg, wParam, lParam);
    }
}

LRESULT CALLBACK ParentSubclassProc(
    HWND hWnd,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData) {
    if (uMsg == WM_NOTIFY) {
        LPNMHDR pnmh = reinterpret_cast<LPNMHDR>(lParam);
        if (pnmh && pnmh->code == NM_CUSTOMDRAW && IsNavigationTreeView(pnmh->hwndFrom)) {
            return HandleNavigationTreeCustomDraw(
                hWnd, uMsg, wParam, lParam, reinterpret_cast<LPNMTVCUSTOMDRAW>(lParam));
        }
    } else if (uMsg == WM_NCDESTROY) {
        g_subclassedParents.erase(hWnd);
        RemoveWindowSubclass(hWnd, ParentSubclassProc, uIdSubclass);
    }

    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK TreeViewSubclassProc(
    HWND hWnd,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData) {
    switch (uMsg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);

            int dx = GetExtraShiftAtY(hWnd, y);
            if (dx != 0) {
                g_hasActiveMouseOrigX = true;
                g_activeMouseOrigX = x;
                lParam = MAKELPARAM(x - dx, y);
                LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
                g_hasActiveMouseOrigX = false;
                return res;
            }
            break;
        }
        case WM_PAINT: {
            g_paintingShiftX = 0;
            PaintCycleCache prevPaintCache = g_paintCache;
            g_paintCache = BuildPaintCycleCache(hWnd);
            LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            g_paintCache = prevPaintCache;
            g_paintingShiftX = 0;
            return res;
        }
        case WM_DPICHANGED:
        case WM_SETTINGCHANGE: {
            g_cachedSpaceIndent.clear();
            break;
        }
        case WM_NCDESTROY: {
            g_subclassedTrees.erase(hWnd);
            RemoveWindowSubclass(hWnd, TreeViewSubclassProc, uIdSubclass);
            break;
        }
    }

    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void EnsureTreeSubclassed(HWND hWnd) {
    if (g_subclassedTrees.find(hWnd) == g_subclassedTrees.end()) {
        if (SetWindowSubclass(hWnd, TreeViewSubclassProc, kTreeSubclassId, 0)) { // [РЕФАКТОРИНГ] kTreeSubclassId
            g_subclassedTrees.insert(hWnd);
        }
    }
    HWND hParent = GetParent(hWnd);
    if (hParent && g_subclassedParents.find(hParent) == g_subclassedParents.end()) {
        if (SetWindowSubclass(hParent, ParentSubclassProc, kParentSubclassId, 0)) { // [РЕФАКТОРИНГ] kParentSubclassId
            g_subclassedParents.insert(hParent);
        }
    }
}

void RemoveAllTreeSubclasses() {
    for (HWND hWnd : g_subclassedTrees) {
        if (IsWindow(hWnd)) {
            RemoveWindowSubclass(hWnd, TreeViewSubclassProc, kTreeSubclassId); // [РЕФАКТОРИНГ] kTreeSubclassId
        }
    }
    g_subclassedTrees.clear();

    for (HWND hParent : g_subclassedParents) {
        if (IsWindow(hParent)) {
            RemoveWindowSubclass(hParent, ParentSubclassProc, kParentSubclassId); // [РЕФАКТОРИНГ] kParentSubclassId
        }
    }
    g_subclassedParents.clear();
}

// ============================================================================
// Перехваты Win32 API и жизненный цикл мода
// ============================================================================

LRESULT HandleTreeGetItemRect(HWND hTree, WPARAM wParam, LPARAM lParam) {
    RECT* pRc = reinterpret_cast<RECT*>(lParam);
    HTREEITEM hItem = *reinterpret_cast<HTREEITEM*>(pRc);
    LRESULT res = SendMessageW_Original(hTree, TVM_GETITEMRECT, wParam, lParam);
    if (res) {
        int dx = GetExtraShiftForItem(hTree, hItem) - g_paintingShiftX;
        if (dx != 0) {
            OffsetRect(pRc, dx, 0);
        }
    }
    return res;
}

LRESULT HandleTreeHitTest(HWND hTree, WPARAM wParam, LPARAM lParam) {
    LPTVHITTESTINFO pHt = reinterpret_cast<LPTVHITTESTINFO>(lParam);
    int origX = pHt->pt.x;

    int dx = GetExtraShiftAtY(hTree, pHt->pt.y);
    if (dx != 0 && (!g_hasActiveMouseOrigX || origX == g_activeMouseOrigX)) {
        pHt->pt.x = origX - dx;
        LRESULT res = SendMessageW_Original(hTree, TVM_HITTEST, wParam, lParam);
        pHt->pt.x = origX;
        return res;
    }
    return SendMessageW_Original(hTree, TVM_HITTEST, wParam, lParam);
}

LRESULT WINAPI SendMessageW_Hook(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (IsNavigationTreeView(hWnd)) {
        EnsureTreeSubclassed(hWnd);

        if (Msg == TVM_GETITEMRECT && wParam != FALSE && lParam) {
            return HandleTreeGetItemRect(hWnd, wParam, lParam);
        } else if (Msg == TVM_HITTEST && lParam) {
            return HandleTreeHitTest(hWnd, wParam, lParam);
        }
    }
    return SendMessageW_Original(hWnd, Msg, wParam, lParam);
}

HWND WINAPI CreateWindowExW_Hook(
    DWORD dwExStyle,
    LPCWSTR lpClassName,
    LPCWSTR lpWindowName,
    DWORD dwStyle,
    int X,
    int Y,
    int nWidth,
    int nHeight,
    HWND hWndParent,
    HMENU hMenu,
    HINSTANCE hInstance,
    LPVOID lpParam) {
    HWND hWnd = CreateWindowExW_Original(
        dwExStyle, lpClassName, lpWindowName, dwStyle,
        X, Y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam);

    if (hWnd && IsNavigationTreeView(hWnd)) {
        EnsureTreeSubclassed(hWnd);
    }
    return hWnd;
}

BOOL WINAPI GdiAlphaBlend_Hook(
    HDC hdcDest,
    int xoriginDest,
    int yoriginDest,
    int wDest,
    int hDest,
    HDC hdcSrc,
    int xoriginSrc,
    int yoriginSrc,
    int wSrc,
    int hSrc,
    BLENDFUNCTION ftn) {
    if (g_paintingShiftX != 0 && g_paintCache.hTree != nullptr && g_paintCache.hasClientRect) {
        if (ShouldCompensatePinIconX(
                xoriginDest, wDest, g_paintCache.rcClient.right, g_paintCache.scrollX, g_paintCache.dpi)) {
            xoriginDest -= g_paintingShiftX;
        }
    }
    return GdiAlphaBlend_Original(
        hdcDest, xoriginDest, yoriginDest, wDest, hDest,
        hdcSrc, xoriginSrc, yoriginSrc, wSrc, hSrc, ftn);
}

BOOL CALLBACK EnumChildProc(HWND hWnd, LPARAM lParam) {
    if (IsNavigationTreeView(hWnd)) {
        if (lParam != 0) {
            SendMessageW_Original(hWnd, TVM_SETINDENT, 0, 0);
            EnsureTreeSubclassed(hWnd);
        }
        InvalidateRect(hWnd, nullptr, TRUE);
    }
    return TRUE;
}

BOOL CALLBACK EnumWindowsProc(HWND hWnd, LPARAM lParam) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hWnd, &pid);
    if (pid == GetCurrentProcessId()) {
        EnumChildWindows(hWnd, EnumChildProc, lParam);
    }
    return TRUE;
}

void RefreshExistingTrees(bool active) {
    g_cachedSpaceIndent.clear();
    EnumWindows(EnumWindowsProc, active ? 1 : 0);
}

void LoadSettings() {
    g_indentSpaces = Wh_GetIntSetting(L"indentSpaces");
    if (g_indentSpaces < 4) {
        g_indentSpaces = 4;
    } else if (g_indentSpaces > 20) {
        g_indentSpaces = 20;
    }
    g_showLines = Wh_GetIntSetting(L"showLines") != 0;
}

BOOL Wh_ModInit() {
    LoadSettings();

    if (!Wh_SetFunctionHook((void*)SendMessageW, (void*)SendMessageW_Hook, (void**)&SendMessageW_Original)) {
        return FALSE;
    }
    if (!Wh_SetFunctionHook((void*)CreateWindowExW, (void*)CreateWindowExW_Hook, (void**)&CreateWindowExW_Original)) {
        return FALSE;
    }

    HMODULE hGdi32 = GetModuleHandleW(L"gdi32.dll");
    if (hGdi32) {
        void* pGdiAlphaBlend = reinterpret_cast<void*>(GetProcAddress(hGdi32, "GdiAlphaBlend"));
        if (pGdiAlphaBlend) {
            Wh_SetFunctionHook(pGdiAlphaBlend, (void*)GdiAlphaBlend_Hook, (void**)&GdiAlphaBlend_Original);
        }
    }

    return TRUE;
}

void Wh_ModAfterInit() {
    RefreshExistingTrees(true);
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    RefreshExistingTrees(true);
}

void Wh_ModUninit() {
    RemoveAllTreeSubclasses();
    RefreshExistingTrees(false);
}
