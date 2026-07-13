/*=============================================================================
  Inventory Management System  –  Enhanced WinAPI GUI
  Compile: g++ -o inventory.exe inventory.cpp -std=c++17 -mwindows -lcomctl32
=============================================================================*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cctype>
#pragma comment(lib, "comctl32.lib")

// ═══════════════════════════════════════════════════════════
//  Data layer  (same binary layout as the original console ver)
// ═══════════════════════════════════════════════════════════
struct Product { int id; char name[50]; int quantity; float price; };
static const char* DATA_FILE = "inventory.dat";

static std::vector<Product> loadProducts() {
    std::vector<Product> v;
    std::ifstream f(DATA_FILE, std::ios::binary);
    Product p;
    while (f.read(reinterpret_cast<char*>(&p), sizeof(p))) v.push_back(p);
    return v;
}
static void saveProducts(const std::vector<Product>& v) {
    std::ofstream f(DATA_FILE, std::ios::binary | std::ios::trunc);
    for (const auto& p : v) f.write(reinterpret_cast<const char*>(&p), sizeof(p));
}
static bool idExists(int id) {
    for (auto& p : loadProducts()) if (p.id == id) return true;
    return false;
}

// ═══════════════════════════════════════════════════════════
//  IDs
// ═══════════════════════════════════════════════════════════
enum {
    IDC_LV=100, IDC_BTN_ADD, IDC_BTN_EDIT, IDC_BTN_DEL,
    IDC_BTN_REFRESH, IDC_EDIT_SEARCH, IDC_BTN_SEARCH, IDC_BTN_CLEAR, IDC_STATUS,
    IDC_F_ID=200, IDC_F_NAME, IDC_F_QTY, IDC_F_PRICE, IDC_F_OK, IDC_F_CANCEL,
    ACC_ADD=300, ACC_EDIT, ACC_DEL, ACC_REFRESH, ACC_SEARCH_FOCUS
};

// ═══════════════════════════════════════════════════════════
//  Layout
// ═══════════════════════════════════════════════════════════
static const int HDR_H  = 70;   // gradient title bar
static const int CARD_H = 90;   // stat cards strip
static const int TOOL_H = 50;   // toolbar
static const int LV_TOP = HDR_H + CARD_H + TOOL_H;
static const int LOW_THR = 5;   // qty <= this → "low stock"

// ═══════════════════════════════════════════════════════════
//  Colour palette
// ═══════════════════════════════════════════════════════════
static const COLORREF C_BG      = RGB(243,246,255);
static const COLORREF C_HDR1    = RGB( 15, 23, 65);
static const COLORREF C_HDR2    = RGB( 55, 80,180);
// Button base colours
static const COLORREF BC_ADD    = RGB( 16,185,129);
static const COLORREF BC_EDIT   = RGB(245,158, 11);
static const COLORREF BC_DEL    = RGB(239, 68, 68);
static const COLORREF BC_REF    = RGB( 99,102,241);
static const COLORREF BC_SRCH   = RGB( 79,112,235);
static const COLORREF BC_CLR    = RGB(100,116,139);
// ListView
static const COLORREF C_ROW_ODD  = RGB(255,255,255);
static const COLORREF C_ROW_EVEN = RGB(238,244,255);
static const COLORREF C_ROW_SEL  = RGB( 79,112,235);
static const COLORREF C_ROW_LOW  = RGB(255,243,199);
static const COLORREF C_ROW_OUT  = RGB(255,228,228);
static const COLORREF C_SEL_TXT  = RGB(255,255,255);
static const COLORREF C_LOW_TXT  = RGB(146, 88,  6);
static const COLORREF C_OUT_TXT  = RGB(180, 28, 28);
// Stat card accents
static const COLORREF CACC[4] = {
    RGB( 99,102,241), RGB( 16,185,129),
    RGB(245,158, 11), RGB(239, 68, 68)
};

// ═══════════════════════════════════════════════════════════
//  Globals
// ═══════════════════════════════════════════════════════════
static HWND      g_hMain=NULL, g_hLV=NULL, g_hStat=NULL, g_hTip=NULL;
static HWND      g_hForm=NULL;
static HINSTANCE g_hInst=NULL;
static HFONT     g_hFUI=NULL, g_hFBig=NULL, g_hFSm=NULL, g_hFHdr=NULL;
static WNDPROC   g_origBtnProc=NULL;
static int       g_hovBtn=-1;
static int       g_sortCol=0;
static bool      g_sortAsc=true;
// Stats (updated on every refresh)
static int   g_sTotal=0, g_sLow=0, g_sOut=0;
static float g_sValue=0.f;
// Currently displayed products (may be a search slice)
static std::vector<Product> g_disp;

// ═══════════════════════════════════════════════════════════
//  GDI helpers
// ═══════════════════════════════════════════════════════════
static HFONT MF(int sz, bool bold=false) {
    return CreateFontA(-sz, 0,0,0, bold?FW_BOLD:FW_NORMAL,
        0,0,0, ANSI_CHARSET, 0,0, CLEARTYPE_QUALITY,
        DEFAULT_PITCH|FF_SWISS, "Segoe UI");
}

// Portable horizontal gradient (64 bands → smooth on any width)
static void GradH(HDC hdc, RECT r, COLORREF c1, COLORREF c2) {
    const int N=64; int w=r.right-r.left;
    for (int i=0;i<N;i++) {
        float t=(float)i/(N-1);
        RECT b={r.left+w*i/N, r.top, r.left+w*(i+1)/N, r.bottom};
        HBRUSH br=CreateSolidBrush(RGB(
            (BYTE)(GetRValue(c1)+(GetRValue(c2)-GetRValue(c1))*t),
            (BYTE)(GetGValue(c1)+(GetGValue(c2)-GetGValue(c1))*t),
            (BYTE)(GetBValue(c1)+(GetBValue(c2)-GetBValue(c1))*t)));
        FillRect(hdc,&b,br); DeleteObject(br);
    }
}

static COLORREF Lighter(COLORREF c, int a=30) {
    int r=(int)GetRValue(c)+a, g2=(int)GetGValue(c)+a, b=(int)GetBValue(c)+a;
    return RGB(r>255?255:r, g2>255?255:g2, b>255?255:b);
}
static COLORREF Darker(COLORREF c, int a=25) {
    int r=(int)GetRValue(c)-a, g2=(int)GetGValue(c)-a, b=(int)GetBValue(c)-a;
    return RGB(r<0?0:r, g2<0?0:g2, b<0?0:b);
}

// Draw a filled rounded rectangle
static void FillRoundRect(HDC hdc, RECT r, int rx, COLORREF clr) {
    HBRUSH br=CreateSolidBrush(clr);
    HPEN   old=(HPEN)SelectObject(hdc,CreatePen(PS_SOLID,1,clr));
    HBRUSH oldb=(HBRUSH)SelectObject(hdc,br);
    RoundRect(hdc,r.left,r.top,r.right,r.bottom,rx,rx);
    DeleteObject(SelectObject(hdc,old));
    DeleteObject(SelectObject(hdc,oldb));
}

// ═══════════════════════════════════════════════════════════
//  Stat-card drawing
// ═══════════════════════════════════════════════════════════
static void DrawCard(HDC hdc, int x, int y, int w, int h,
                     COLORREF acc, const char* title,
                     const char* val,  const char* sub) {
    // White card background
    RECT cr={x,y,x+w,y+h};
    FillRoundRect(hdc,cr,6,RGB(255,255,255));
    // Border
    HPEN hp=CreatePen(PS_SOLID,1,RGB(220,226,242));
    HPEN op=(HPEN)SelectObject(hdc,hp);
    HBRUSH ob=(HBRUSH)SelectObject(hdc,GetStockObject(NULL_BRUSH));
    RoundRect(hdc,x,y,x+w,y+h,6,6);
    SelectObject(hdc,op); SelectObject(hdc,ob); DeleteObject(hp);
    // Left accent bar
    FillRoundRect(hdc,{x,y,x+5,y+h},4,acc);
    // Text
    SetBkMode(hdc,TRANSPARENT);
    HFONT hfOld=(HFONT)SelectObject(hdc,g_hFSm);
    // Title
    SetTextColor(hdc,RGB(110,120,155));
    RECT tr={x+14,y+8,x+w-4,y+26};
    DrawTextA(hdc,title,-1,&tr,DT_LEFT|DT_SINGLELINE);
    // Big value
    SelectObject(hdc,g_hFBig);
    SetTextColor(hdc,acc);
    RECT vr={x+14,y+22,x+w-4,y+64};
    DrawTextA(hdc,val,-1,&vr,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
    // Sub text
    SelectObject(hdc,g_hFSm);
    SetTextColor(hdc,RGB(140,150,175));
    RECT sr={x+14,y+60,x+w-4,y+h-4};
    DrawTextA(hdc,sub,-1,&sr,DT_LEFT|DT_SINGLELINE);
    SelectObject(hdc,hfOld);
}

static void DrawHeader(HDC hdc, int winW) {
    RECT r={0,0,winW,HDR_H};
    GradH(hdc,r,C_HDR1,C_HDR2);
    SetBkMode(hdc,TRANSPARENT);
    // Icon-dot accent strip
    HBRUSH ab=CreateSolidBrush(RGB(99,130,255));
    RECT ac={0,0,5,HDR_H}; FillRect(hdc,&ac,ab); DeleteObject(ab);
    // Title
    HFONT hfOld=(HFONT)SelectObject(hdc,g_hFHdr);
    SetTextColor(hdc,RGB(255,255,255));
    RECT tr={20,12,winW-10,HDR_H-24};
    DrawTextA(hdc,"Inventory Management System",-1,&tr,DT_LEFT|DT_SINGLELINE);
    // Subtitle
    SelectObject(hdc,g_hFSm);
    SetTextColor(hdc,RGB(170,185,235));
    RECT sr={22,HDR_H-22,winW,HDR_H-4};
    DrawTextA(hdc,"Track, manage and organize your stock  |  Ctrl+A Add  |  F2 Edit  |  Del Delete  |  F5 Refresh  |  Ctrl+F Search",
              -1,&sr,DT_LEFT|DT_SINGLELINE);
    SelectObject(hdc,hfOld);
}

static void DrawCards(HDC hdc, int winW) {
    // Fill card zone with background
    RECT bg={0,HDR_H,winW,HDR_H+CARD_H};
    HBRUSH hb=CreateSolidBrush(C_BG); FillRect(hdc,&bg,hb); DeleteObject(hb);

    int M=10, gap=8;
    int cw=(winW-2*M-3*gap)/4, ch=CARD_H-2*M, cy=HDR_H+M;
    char v[32];

    snprintf(v,sizeof(v),"%d",g_sTotal);
    DrawCard(hdc,M,              cy,cw,ch,CACC[0],"TOTAL PRODUCTS",v,"in stock");
    snprintf(v,sizeof(v),"%.0f",g_sValue);
    DrawCard(hdc,M+cw+gap,       cy,cw,ch,CACC[1],"TOTAL VALUE",v,"INR");
    snprintf(v,sizeof(v),"%d",g_sLow);
    DrawCard(hdc,M+2*(cw+gap),   cy,cw,ch,CACC[2],"LOW STOCK",v,"qty <= 5");
    snprintf(v,sizeof(v),"%d",g_sOut);
    DrawCard(hdc,M+3*(cw+gap),   cy,cw,ch,CACC[3],"OUT OF STOCK",v,"qty = 0");
}

// ═══════════════════════════════════════════════════════════
//  Stats
// ═══════════════════════════════════════════════════════════
static void UpdateStats() {
    auto p=loadProducts();
    g_sTotal=(int)p.size(); g_sValue=0; g_sLow=0; g_sOut=0;
    for (auto& x:p) {
        g_sValue+=x.price*x.quantity;
        if (x.quantity==0) g_sOut++;
        else if (x.quantity<=LOW_THR) g_sLow++;
    }
}

// ═══════════════════════════════════════════════════════════
//  ListView
// ═══════════════════════════════════════════════════════════
static void LVC(HWND h, int col, const char* t, int w, int fmt=LVCFMT_LEFT) {
    LVCOLUMNA c={}; c.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_SUBITEM|LVCF_FMT;
    c.fmt=fmt; c.iSubItem=col; c.pszText=(char*)t; c.cx=w;
    ListView_InsertColumn(h,col,&c);
}
static void LVSet(HWND h, int row, int col, const char* txt) {
    LVITEMA lvi={}; lvi.mask=LVIF_TEXT; lvi.iItem=row;
    lvi.iSubItem=col; lvi.pszText=(char*)txt;
    if (col==0) ListView_InsertItem(h,&lvi);
    else        ListView_SetItem(h,&lvi);
}

static void SortProds(std::vector<Product>& v) {
    std::sort(v.begin(),v.end(),[](const Product& a, const Product& b){
        bool r;
        switch(g_sortCol){
        case 1: r=strcmp(a.name,b.name)<0; break;
        case 2: r=a.quantity<b.quantity;   break;
        case 3: r=a.price<b.price;         break;
        default:r=a.id<b.id;
        }
        return g_sortAsc?r:!r;
    });
}

static void PopulateLV(const std::vector<Product>& prods) {
    g_disp=prods;
    ListView_DeleteAllItems(g_hLV);
    char buf[64];
    for (int i=0;i<(int)prods.size();i++){
        const auto& p=prods[i];
        snprintf(buf,sizeof(buf),"%d",p.id);       LVSet(g_hLV,i,0,buf);
        LVSet(g_hLV,i,1,p.name);
        snprintf(buf,sizeof(buf),"%d",p.quantity); LVSet(g_hLV,i,2,buf);
        snprintf(buf,sizeof(buf),"%.2f",p.price);  LVSet(g_hLV,i,3,buf);
    }
    snprintf(buf,sizeof(buf),"  %d product(s)   |   Total Value: INR %.2f",
             (int)prods.size(), g_sValue);
    SetWindowTextA(g_hStat,buf);
}

static void DoRefreshAll() {
    UpdateStats();
    auto prods=loadProducts();
    SortProds(prods);
    PopulateLV(prods);
    // Invalidate header+cards
    if (g_hMain) {
        RECT rc; GetClientRect(g_hMain,&rc); rc.bottom=HDR_H+CARD_H;
        InvalidateRect(g_hMain,&rc,FALSE);
    }
}

// ═══════════════════════════════════════════════════════════
//  Owner-drawn button
// ═══════════════════════════════════════════════════════════
static COLORREF BtnBaseColor(int id) {
    switch(id){
    case IDC_BTN_ADD:     case ACC_ADD:    return BC_ADD;
    case IDC_BTN_EDIT:    case ACC_EDIT:   return BC_EDIT;
    case IDC_BTN_DEL:     case ACC_DEL:    return BC_DEL;
    case IDC_BTN_REFRESH: case ACC_REFRESH:return BC_REF;
    case IDC_BTN_SEARCH:  return BC_SRCH;
    case IDC_BTN_CLEAR:   return BC_CLR;
    case IDC_F_OK:        return BC_ADD;
    case IDC_F_CANCEL:    return BC_CLR;
    default:              return RGB(130,130,130);
    }
}

static void DrawODBtn(LPDRAWITEMSTRUCT di) {
    int  id      = di->CtlID;
    bool hov     = (g_hovBtn == id);
    bool pressed = (di->itemState & ODS_SELECTED) != 0;
    COLORREF base = BtnBaseColor(id);
    COLORREF bg   = pressed ? Darker(base,30) : (hov ? Lighter(base,22) : base);

    // Fill
    FillRoundRect(di->hDC, di->rcItem, 5, bg);

    // Top-edge sheen (not when pressed)
    if (!pressed) {
        HPEN hp=CreatePen(PS_SOLID,1,Lighter(bg,35));
        HPEN op=(HPEN)SelectObject(di->hDC,hp);
        MoveToEx(di->hDC,di->rcItem.left+2, di->rcItem.top+1,NULL);
        LineTo  (di->hDC,di->rcItem.right-2,di->rcItem.top+1);
        SelectObject(di->hDC,op); DeleteObject(hp);
    }

    // Label
    char txt[64]={};
    GetWindowTextA(di->hwndItem,txt,sizeof(txt));
    SetBkMode(di->hDC,TRANSPARENT);
    SetTextColor(di->hDC,RGB(255,255,255));
    HFONT hfOld=(HFONT)SelectObject(di->hDC,g_hFUI);
    RECT tr=di->rcItem;
    if (pressed) OffsetRect(&tr,1,1);
    DrawTextA(di->hDC,txt,-1,&tr,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    SelectObject(di->hDC,hfOld);

    // Focus rect
    if (di->itemState & ODS_FOCUS) DrawFocusRect(di->hDC,&di->rcItem);
}

// ── Button hover detection via subclassing ────────────────
static LRESULT CALLBACK BtnSubProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    int id=GetDlgCtrlID(h);
    switch(msg){
    case WM_MOUSEMOVE:
        if (g_hovBtn!=id){
            g_hovBtn=id;
            TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,h,0};
            TrackMouseEvent(&tme);
            InvalidateRect(h,NULL,FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        g_hovBtn=-1;
        InvalidateRect(h,NULL,FALSE);
        break;
    }
    return CallWindowProcA(g_origBtnProc,h,msg,wp,lp);
}
static void SubBtn(HWND h) {
    if (!g_origBtnProc)
        g_origBtnProc=(WNDPROC)GetWindowLongPtrA(h,GWLP_WNDPROC);
    SetWindowLongPtrA(h,GWLP_WNDPROC,(LONG_PTR)BtnSubProc);
}

// ── Add tooltip to a control ──────────────────────────────
static void AddTip(HWND hCtl, const char* tip) {
    if (!g_hTip) return;
    TOOLINFOA ti={sizeof(ti)};
    ti.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
    ti.hwnd=g_hMain; ti.uId=(UINT_PTR)hCtl;
    ti.lpszText=(char*)tip;
    SendMessageA(g_hTip,TTM_ADDTOOLA,0,(LPARAM)&ti);
}

// ═══════════════════════════════════════════════════════════
//  Product Form  (modal popup)
// ═══════════════════════════════════════════════════════════
struct FormState { bool isEdit, ok; Product prod; };
static FormState g_fs;

static LRESULT CALLBACK FormProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg){
    case WM_CREATE: {
        HFONT hf=MF(13);
        auto lbl=[&](const char* t, int y){
            HWND h=CreateWindowA("STATIC",t,WS_CHILD|WS_VISIBLE|SS_RIGHT,
                12,y+3,104,22,hWnd,NULL,g_hInst,NULL);
            SendMessageA(h,WM_SETFONT,(WPARAM)hf,TRUE);
        };
        auto edt=[&](int id, int y, bool ro=false)->HWND{
            HWND h=CreateWindowExA(WS_EX_CLIENTEDGE,"EDIT","",
                WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL|(ro?ES_READONLY:0),
                122,y,230,26,hWnd,(HMENU)(size_t)id,g_hInst,NULL);
            SendMessageA(h,WM_SETFONT,(WPARAM)hf,TRUE);
            return h;
        };
        auto mkb=[&](const char* t, int id, int x, int y, int w){
            HWND h=CreateWindowA("BUTTON",t,WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
                x,y,w,32,hWnd,(HMENU)(size_t)id,g_hInst,NULL);
            SendMessageA(h,WM_SETFONT,(WPARAM)hf,TRUE);
            SubBtn(h);
        };

        lbl("Product ID :", 28);  edt(IDC_F_ID,   28, g_fs.isEdit);
        lbl("Name :",        64);  edt(IDC_F_NAME, 64);
        lbl("Quantity :",   100);  edt(IDC_F_QTY, 100);
        lbl("Price (INR) :",136);  edt(IDC_F_PRICE,136);
        mkb("Save",   IDC_F_OK,     122,182,108);
        mkb("Cancel", IDC_F_CANCEL, 238,182,114);

        if (g_fs.isEdit) {
            char b[64];
            snprintf(b,sizeof(b),"%d",g_fs.prod.id);
            SetDlgItemTextA(hWnd,IDC_F_ID,b);
            SetDlgItemTextA(hWnd,IDC_F_NAME,g_fs.prod.name);
            snprintf(b,sizeof(b),"%d",g_fs.prod.quantity);
            SetDlgItemTextA(hWnd,IDC_F_QTY,b);
            snprintf(b,sizeof(b),"%.2f",g_fs.prod.price);
            SetDlgItemTextA(hWnd,IDC_F_PRICE,b);
        }
        SetFocus(GetDlgItem(hWnd,g_fs.isEdit?IDC_F_NAME:IDC_F_ID));
        return 0;
    }
    case WM_DRAWITEM: DrawODBtn((LPDRAWITEMSTRUCT)lParam); return TRUE;
    case WM_PAINT: {
        // Coloured title strip inside client area
        PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps);
        RECT r={0,0,9999,HDR_H-14}; GetClientRect(hWnd,&r); r.bottom=50;
        GradH(hdc,r,C_HDR1,C_HDR2);
        SetBkMode(hdc,TRANSPARENT);
        SetTextColor(hdc,RGB(255,255,255));
        HFONT hfOld=(HFONT)SelectObject(hdc,g_hFUI);
        char t[64]; GetWindowTextA(hWnd,t,sizeof(t));
        RECT tr={14,14,r.right,46};
        DrawTextA(hdc,t,-1,&tr,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
        SelectObject(hdc,hfOld);
        EndPaint(hWnd,&ps);
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT rc; GetClientRect(hWnd,&rc);
        FillRect((HDC)wParam,&rc,CreateSolidBrush(RGB(248,250,255)));
        return 1;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc=(HDC)wParam;
        SetBkColor(hdc,RGB(248,250,255));
        SetTextColor(hdc,RGB(30,40,90));
        static HBRUSH hbg=CreateSolidBrush(RGB(248,250,255));
        return (LRESULT)hbg;
    }
    case WM_COMMAND: {
        int cid=LOWORD(wParam);
        if (cid==IDC_F_CANCEL){ g_fs.ok=false; DestroyWindow(hWnd); return 0; }
        if (cid==IDC_F_OK){
            char b[64]; Product p={};
            if (!g_fs.isEdit){
                GetDlgItemTextA(hWnd,IDC_F_ID,b,sizeof(b));
                if (!b[0]){ MessageBoxA(hWnd,"Product ID required.","Validation",MB_ICONWARNING); return 0; }
                p.id=atoi(b);
                if (p.id<=0){ MessageBoxA(hWnd,"ID must be a positive integer.","Validation",MB_ICONWARNING); return 0; }
                if (idExists(p.id)){ MessageBoxA(hWnd,"That ID already exists.","Validation",MB_ICONWARNING); return 0; }
            } else { p.id=g_fs.prod.id; }
            GetDlgItemTextA(hWnd,IDC_F_NAME,p.name,sizeof(p.name));
            if (!p.name[0]){ MessageBoxA(hWnd,"Name required.","Validation",MB_ICONWARNING); return 0; }
            GetDlgItemTextA(hWnd,IDC_F_QTY,b,sizeof(b));  p.quantity=atoi(b);
            GetDlgItemTextA(hWnd,IDC_F_PRICE,b,sizeof(b)); p.price=(float)atof(b);
            if (p.quantity<0||p.price<0){ MessageBoxA(hWnd,"Qty and Price must be >= 0.","Validation",MB_ICONWARNING); return 0; }
            g_fs.prod=p; g_fs.ok=true; DestroyWindow(hWnd);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam==VK_ESCAPE){ g_fs.ok=false; DestroyWindow(hWnd); }
        return 0;
    case WM_DESTROY:
        EnableWindow(g_hMain,TRUE);
        SetForegroundWindow(g_hMain);
        g_hForm=NULL;
        return 0;
    }
    return DefWindowProcA(hWnd,msg,wParam,lParam);
}

static bool ShowForm(bool isEdit, Product* src=nullptr) {
    g_fs={isEdit,false,{}};
    if (isEdit&&src) g_fs.prod=*src;
    RECT rc; GetWindowRect(g_hMain,&rc);
    int fw=380, fh=242;
    g_hForm=CreateWindowExA(
        WS_EX_DLGMODALFRAME|WS_EX_TOPMOST,
        "InvForm",
        isEdit?"Edit Product":"Add New Product",
        WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,
        (rc.left+rc.right)/2-fw/2, (rc.top+rc.bottom)/2-fh/2-30,
        fw, fh, g_hMain,NULL,g_hInst,NULL);
    EnableWindow(g_hMain,FALSE);
    MSG m;
    while (g_hForm&&GetMessage(&m,NULL,0,0))
        { TranslateMessage(&m); DispatchMessage(&m); }
    return g_fs.ok;
}

// ═══════════════════════════════════════════════════════════
//  CRUD
// ═══════════════════════════════════════════════════════════
static int SelRow() { return ListView_GetNextItem(g_hLV,-1,LVNI_SELECTED); }

static void DoAdd() {
    if (!ShowForm(false)) return;
    std::ofstream f(DATA_FILE,std::ios::binary|std::ios::app);
    f.write(reinterpret_cast<char*>(&g_fs.prod),sizeof(Product));
    DoRefreshAll();
    MessageBoxA(g_hMain,"Product added successfully!","Added",MB_ICONINFORMATION);
}
static void DoEdit() {
    int s=SelRow();
    if (s<0||s>=(int)g_disp.size()){ MessageBoxA(g_hMain,"Select a product to edit.","",MB_ICONWARNING); return; }
    Product orig=g_disp[s];
    if (!ShowForm(true,&orig)) return;
    auto prods=loadProducts();
    for (auto& p:prods) if (p.id==orig.id){ p=g_fs.prod; break; }
    saveProducts(prods);
    DoRefreshAll();
    MessageBoxA(g_hMain,"Product updated!","Updated",MB_ICONINFORMATION);
}
static void DoDelete() {
    int s=SelRow();
    if (s<0||s>=(int)g_disp.size()){ MessageBoxA(g_hMain,"Select a product to delete.","",MB_ICONWARNING); return; }
    // Don't delete while editing search results if nothing was selected
    if (GetFocus()==GetDlgItem(g_hMain,IDC_EDIT_SEARCH)) return;
    char msg[128];
    snprintf(msg,sizeof(msg),"Delete \"%s\" (ID %d)?\nThis cannot be undone.",
             g_disp[s].name, g_disp[s].id);
    if (MessageBoxA(g_hMain,msg,"Confirm Delete",MB_YESNO|MB_ICONQUESTION)!=IDYES) return;
    int delId=g_disp[s].id;
    auto prods=loadProducts();
    prods.erase(std::remove_if(prods.begin(),prods.end(),
        [delId](const Product& p){ return p.id==delId; }),prods.end());
    saveProducts(prods);
    DoRefreshAll();
}
static void DoSearch() {
    char q[64]={};
    GetDlgItemTextA(g_hMain,IDC_EDIT_SEARCH,q,sizeof(q));
    if (!q[0]){ DoRefreshAll(); return; }
    char ql[64];
    for (int i=0;q[i];i++) ql[i]=(char)tolower((unsigned char)q[i]);
    ql[strlen(q)]=0;
    bool num=true;
    for (int i=0;q[i];i++) if (!isdigit((unsigned char)q[i])){ num=false; break; }
    int sid=num?atoi(q):-1;
    auto prods=loadProducts();
    std::vector<Product> hits;
    for (auto& p:prods){
        if (num&&p.id==sid){ hits.push_back(p); continue; }
        char nl[50];
        for (int i=0;p.name[i];i++) nl[i]=(char)tolower((unsigned char)p.name[i]);
        nl[strlen(p.name)]=0;
        if (strstr(nl,ql)) hits.push_back(p);
    }
    PopulateLV(hits);
    char sb[90]; snprintf(sb,sizeof(sb),"  Search '%s': %d result(s)",q,(int)hits.size());
    SetWindowTextA(g_hStat,sb);
}

// ═══════════════════════════════════════════════════════════
//  Main Window
// ═══════════════════════════════════════════════════════════
static LRESULT CALLBACK MainProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg){

    // ── Create all controls ──────────────────────────────
    case WM_CREATE: {
        g_hMain=hWnd;
        g_hFUI  = MF(13);
        g_hFBig = MF(22,true);
        g_hFSm  = MF(11);
        g_hFHdr = MF(18,true);

        // Tooltip control
        g_hTip=CreateWindowExA(WS_EX_TOPMOST,"tooltips_class32","",
            WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,0,0,0,0,hWnd,NULL,g_hInst,NULL);
        SendMessageA(g_hTip,TTM_SETMAXTIPWIDTH,0,260);

        int by=HDR_H+CARD_H+9, bh=32, bx=12;
        auto MkBtn=[&](const char* t, int id, int w)->HWND{
            HWND h=CreateWindowA("BUTTON",t,WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
                bx,by,w,bh,hWnd,(HMENU)(size_t)id,g_hInst,NULL);
            SendMessageA(h,WM_SETFONT,(WPARAM)g_hFUI,TRUE);
            SubBtn(h); bx+=w+6;
            return h;
        };

        HWND hAdd=MkBtn("+ Add",    IDC_BTN_ADD,    88);
        HWND hEdt=MkBtn("Edit",     IDC_BTN_EDIT,   72);
        HWND hDel=MkBtn("Delete",   IDC_BTN_DEL,    72);
        HWND hRef=MkBtn("Refresh",  IDC_BTN_REFRESH,82);

        AddTip(hAdd,"Add a new product  [Ctrl+A]");
        AddTip(hEdt,"Edit selected product  [F2]");
        AddTip(hDel,"Delete selected product  [Delete]");
        AddTip(hRef,"Reload from disk  [F5]");

        // Search
        HWND hSL=CreateWindowA("STATIC","Search:",WS_CHILD|WS_VISIBLE,
            bx+10,by+7,58,20,hWnd,NULL,g_hInst,NULL);
        SendMessageA(hSL,WM_SETFONT,(WPARAM)g_hFUI,TRUE);

        HWND hSrch=CreateWindowExA(WS_EX_CLIENTEDGE,"EDIT","",
            WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,
            bx+70,by+2,205,bh,hWnd,(HMENU)IDC_EDIT_SEARCH,g_hInst,NULL);
        SendMessageA(hSrch,WM_SETFONT,(WPARAM)g_hFUI,TRUE);
        AddTip(hSrch,"Search by ID or name (live)  [Ctrl+F]");
        bx+=70+205+4;

        HWND hGo  =MkBtn("Go",    IDC_BTN_SEARCH, 50);
        HWND hClr =MkBtn("Clear", IDC_BTN_CLEAR,  56);
        AddTip(hGo, "Run search"); AddTip(hClr,"Clear search");

        // ListView
        g_hLV=CreateWindowExA(WS_EX_CLIENTEDGE,WC_LISTVIEWA,"",
            WS_CHILD|WS_VISIBLE|LVS_REPORT|LVS_SHOWSELALWAYS|LVS_SINGLESEL,
            0,LV_TOP,200,200,hWnd,(HMENU)IDC_LV,g_hInst,NULL);
        SendMessageA(g_hLV,WM_SETFONT,(WPARAM)g_hFUI,TRUE);
        ListView_SetExtendedListViewStyle(g_hLV,
            LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES|LVS_EX_HEADERDRAGDROP|
            LVS_EX_DOUBLEBUFFER);

        LVC(g_hLV,0,"ID",       75, LVCFMT_CENTER);
        LVC(g_hLV,1,"Product Name",290,LVCFMT_LEFT);
        LVC(g_hLV,2,"Quantity", 110, LVCFMT_CENTER);
        LVC(g_hLV,3,"Price (INR)",160,LVCFMT_RIGHT);

        // Status bar
        g_hStat=CreateWindowA(STATUSCLASSNAMEA,"  Ready",
            WS_CHILD|WS_VISIBLE|SBARS_SIZEGRIP,0,0,0,0,
            hWnd,(HMENU)IDC_STATUS,g_hInst,NULL);
        SendMessageA(g_hStat,WM_SETFONT,(WPARAM)g_hFUI,TRUE);

        DoRefreshAll();
        (void)hSL; (void)hGo; (void)hClr;
        return 0;
    }

    // ── Resize: keep ListView filling the client area ────
    case WM_SIZE: {
        int w=LOWORD(lParam), h=HIWORD(lParam);
        SendMessageA(g_hStat,WM_SIZE,0,0);
        RECT sr; GetWindowRect(g_hStat,&sr);
        int sh=sr.bottom-sr.top;
        SetWindowPos(g_hLV,NULL,0,LV_TOP,w,h-LV_TOP-sh,SWP_NOZORDER);
        InvalidateRect(hWnd,NULL,FALSE);  // repaint header+cards
        return 0;
    }

    // ── Paint header + stat cards ────────────────────────
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps);
        RECT rc; GetClientRect(hWnd,&rc);
        DrawHeader(hdc,rc.right);
        DrawCards(hdc,rc.right);
        EndPaint(hWnd,&ps);
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT rc; GetClientRect(hWnd,&rc);
        rc.top=HDR_H+CARD_H;
        HBRUSH hb=CreateSolidBrush(C_BG);
        FillRect((HDC)wParam,&rc,hb); DeleteObject(hb);
        return 1;
    }

    // ── Owner-draw buttons ───────────────────────────────
    case WM_DRAWITEM:
        if (((LPDRAWITEMSTRUCT)lParam)->CtlType==ODT_BUTTON)
            DrawODBtn((LPDRAWITEMSTRUCT)lParam);
        return TRUE;

    // ── ListView custom draw (row colours) ───────────────
    case WM_NOTIFY: {
        NMHDR* nm=(NMHDR*)lParam;
        // Double-click = edit
        if (nm->hwndFrom==g_hLV&&nm->code==NM_DBLCLK) { DoEdit(); return 0; }
        // Column click = sort
        if (nm->hwndFrom==g_hLV&&nm->code==LVN_COLUMNCLICK) {
            NMLISTVIEW* nml=(NMLISTVIEW*)lParam;
            if (g_sortCol==nml->iSubItem) g_sortAsc=!g_sortAsc;
            else { g_sortCol=nml->iSubItem; g_sortAsc=true; }
            DoRefreshAll();
            return 0;
        }
        // Custom draw
        if (nm->hwndFrom==g_hLV&&nm->code==NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* cd=(NMLVCUSTOMDRAW*)lParam;
            switch(cd->nmcd.dwDrawStage){
            case CDDS_PREPAINT:
                SetWindowLongPtrA(hWnd,DWLP_MSGRESULT,(LONG_PTR)CDRF_NOTIFYITEMDRAW);
                return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT: {
                int row=(int)cd->nmcd.dwItemSpec;
                bool sel=(ListView_GetItemState(g_hLV,row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
                const Product* p=(row<(int)g_disp.size())?&g_disp[row]:nullptr;
                COLORREF bg, fg;
                if (sel) {
                    bg=C_ROW_SEL; fg=C_SEL_TXT;
                } else if (p&&p->quantity==0) {
                    bg=C_ROW_OUT; fg=C_OUT_TXT;
                } else if (p&&p->quantity<=LOW_THR) {
                    bg=C_ROW_LOW; fg=C_LOW_TXT;
                } else {
                    bg=(row%2==0)?C_ROW_ODD:C_ROW_EVEN; fg=RGB(30,40,80);
                }
                cd->clrText=fg; cd->clrTextBk=bg;
                SetWindowLongPtrA(hWnd,DWLP_MSGRESULT,(LONG_PTR)CDRF_NEWFONT);
                return CDRF_NEWFONT;
            }
            }
        }
        return 0;
    }

    // ── Keyboard shortcuts (via accelerator table) ───────
    case WM_COMMAND: {
        switch(LOWORD(wParam)){
        case IDC_BTN_ADD:
        case ACC_ADD:     DoAdd();    break;
        case IDC_BTN_EDIT:
        case ACC_EDIT:    DoEdit();   break;
        case IDC_BTN_DEL:
        case ACC_DEL:
            // Only trigger if search box does NOT have focus
            if (GetFocus()!=GetDlgItem(hWnd,IDC_EDIT_SEARCH)) DoDelete();
            break;
        case IDC_BTN_REFRESH:
        case ACC_REFRESH: DoRefreshAll(); break;
        case IDC_BTN_SEARCH: DoSearch(); break;
        case IDC_BTN_CLEAR:
            SetDlgItemTextA(hWnd,IDC_EDIT_SEARCH,"");
            DoRefreshAll();
            break;
        case ACC_SEARCH_FOCUS:
            SetFocus(GetDlgItem(hWnd,IDC_EDIT_SEARCH));
            break;
        case IDC_EDIT_SEARCH:
            if (HIWORD(wParam)==EN_CHANGE) DoSearch();  // live search
            break;
        }
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hWnd,msg,wParam,lParam);
}

// ═══════════════════════════════════════════════════════════
//  WinMain
// ═══════════════════════════════════════════════════════════
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    g_hInst=hInst;

    INITCOMMONCONTROLSEX icex={sizeof(icex),
        ICC_LISTVIEW_CLASSES|ICC_BAR_CLASSES|ICC_TAB_CLASSES};
    InitCommonControlsEx(&icex);

    // Main window class
    WNDCLASSA wc={};
    wc.lpfnWndProc=MainProc; wc.hInstance=hInst;
    wc.lpszClassName="InvMain";
    wc.hIcon=LoadIconA(NULL,IDI_APPLICATION);
    wc.hCursor=LoadCursorA(NULL,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    RegisterClassA(&wc);

    // Form class
    WNDCLASSA fc={};
    fc.lpfnWndProc=FormProc; fc.hInstance=hInst;
    fc.lpszClassName="InvForm";
    fc.hCursor=LoadCursorA(NULL,IDC_ARROW);
    fc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    RegisterClassA(&fc);

    // Accelerator table (keyboard shortcuts)
    ACCEL accels[]={
        {FCONTROL|FVIRTKEY, 'A',     IDC_BTN_ADD},         // Ctrl+A  → Add
        {FVIRTKEY,          VK_F2,   IDC_BTN_EDIT},        // F2      → Edit
        {FVIRTKEY,          VK_DELETE,IDC_BTN_DEL},        // Del     → Delete
        {FVIRTKEY,          VK_F5,   IDC_BTN_REFRESH},     // F5      → Refresh
        {FCONTROL|FVIRTKEY, 'F',     ACC_SEARCH_FOCUS},    // Ctrl+F  → Focus search
    };
    HACCEL hAccel=CreateAcceleratorTable(accels,5);

    HWND hWnd=CreateWindowExA(
        0,"InvMain","Inventory Management System",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT, 900, 600,
        NULL,NULL,hInst,NULL);

    ShowWindow(hWnd,nCmdShow);
    UpdateWindow(hWnd);

    MSG m;
    while(GetMessage(&m,NULL,0,0)){
        if (!TranslateAccelerator(hWnd,hAccel,&m)){
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
    }
    return (int)m.wParam;
}