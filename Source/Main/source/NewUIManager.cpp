
#include "stdafx.h"
#include "NewUIManager.h"
#include "./Utilities/Log/ErrorReport.h"
#include "Interfaces.h"
#ifndef ENABLE_FRAME_TELEMETRY
#define ENABLE_FRAME_TELEMETRY 0
#endif

#ifndef ENABLE_UI_MANAGER_SORT_CACHE
#define ENABLE_UI_MANAGER_SORT_CACHE 1
#endif

#ifndef ENABLE_UI_KEY_GETFOCUS_HOIST
#define ENABLE_UI_KEY_GETFOCUS_HOIST 1
#endif

#if ENABLE_UI_MANAGER_SORT_CACHE
//. Sort-order cache for m_vecUI (CNewUIManager is a single instance).
//. flag == true -> m_vecUI is NOT in the order that comparator needs.
//. Any mutation of m_vecUI marks all three flags; each executed sort
//. clears its own flag and marks the other two (order changed target).
static bool g_bUISortDirtyDepthRev = true;		//. order for CompareLayerDepthReverse
static bool g_bUISortDirtyKeyEvent = true;		//. order for CompareKeyEventOrder
static bool g_bUISortDirtyDepth = true;			//. order for CompareLayerDepth

static void MarkUISortAllDirty()
{
	g_bUISortDirtyDepthRev = true;
	g_bUISortDirtyKeyEvent = true;
	g_bUISortDirtyDepth = true;
}
#endif // ENABLE_UI_MANAGER_SORT_CACHE

#if ENABLE_FRAME_TELEMETRY
//. 8d micro-telemetry: split MoveSys (Lua Generic_Call) vs C++ window loops inside CNewUIManager.
static double g_uiTelLuaMouseMs = 0.0;
static double g_uiTelLuaKeyMs = 0.0;
static double g_uiTelLuaProcMs = 0.0;
static double g_uiTelCppUpdateMs = 0.0;		//. sum of the 3 Update* C++ loop segments
static double g_uiTelCppRenderMs = 0.0;

static LARGE_INTEGER g_uiTelFreq = { 0 };
static bool g_uiTelFreqReady = false;

static void UIMgrTelTick(LARGE_INTEGER& t)
{
	if (!g_uiTelFreqReady)
	{
		QueryPerformanceFrequency(&g_uiTelFreq);
		g_uiTelFreqReady = true;
	}
	QueryPerformanceCounter(&t);
}

static double UIMgrTelElapsedMs(const LARGE_INTEGER& t)
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return static_cast<double>(now.QuadPart - t.QuadPart) * 1000.0 / static_cast<double>(g_uiTelFreq.QuadPart);
}

void UIMgrSubTimers_FetchAndReset(double* pOut)
{
	pOut[0] = g_uiTelLuaMouseMs;
	pOut[1] = g_uiTelLuaKeyMs;
	pOut[2] = g_uiTelLuaProcMs;
	pOut[3] = g_uiTelCppUpdateMs;
	pOut[4] = g_uiTelCppRenderMs;
	g_uiTelLuaMouseMs = 0.0;
	g_uiTelLuaKeyMs = 0.0;
	g_uiTelLuaProcMs = 0.0;
	g_uiTelCppUpdateMs = 0.0;
	g_uiTelCppRenderMs = 0.0;
}

//. 8e Top-5 per-window Render telemetry (fixed-cap accumulator table; own 1 Hz gate inside CNewUIManager::Render).
#define UI_TOP5_CAP 128

struct SUIRenderTelEntry
{
	SEASON3B::CNewUIObj* pWnd;
	double msTotal;
};

static SUIRenderTelEntry g_uiTop5[UI_TOP5_CAP];
static int g_uiTop5Cnt = 0;
static unsigned int g_uiRenderFrames = 0;
static LARGE_INTEGER g_uiTop5LastOut = { 0 };
static bool g_uiTop5LastOutReady = false;

static void UIMgrTop5Accum(SEASON3B::CNewUIObj* pWnd, double ms)
{
	for(int i = 0; i < g_uiTop5Cnt; i++)
	{
		if(g_uiTop5[i].pWnd == pWnd)
		{
			g_uiTop5[i].msTotal += ms;
			return;
		}
	}

	if(g_uiTop5Cnt < UI_TOP5_CAP)
	{
		g_uiTop5[g_uiTop5Cnt].pWnd = pWnd;
		g_uiTop5[g_uiTop5Cnt].msTotal = ms;
		g_uiTop5Cnt++;
	}
}

static void UIMgrTop5Reset()
{
	g_uiTop5Cnt = 0;
	g_uiRenderFrames = 0;
}
#endif // ENABLE_FRAME_TELEMETRY

using namespace SEASON3B;

SEASON3B::CNewUIManager::CNewUIManager() 
{
	m_pActiveMouseUIObj = NULL;
	m_pActiveKeyUIObj = NULL;
#ifdef PBG_MOD_STAMINA_UI
	m_nShowUICnt =0;
#endif //PBG_MOD_STAMINA_UI
}

SEASON3B::CNewUIManager::~CNewUIManager() 
{ 
	RemoveAllUIObjs(); 
}

void SEASON3B::CNewUIManager::AddUIObj(DWORD dwKey, CNewUIObj* pUIObj)
{
	type_map_uibase::iterator mi = m_mapUI.find(dwKey);
	if(mi == m_mapUI.end())
	{
		m_vecUI.push_back(pUIObj);
		m_mapUI.insert( type_map_uibase::value_type(dwKey, pUIObj) );
#if ENABLE_UI_MANAGER_SORT_CACHE
		MarkUISortAllDirty();
#endif
	}
}

void SEASON3B::CNewUIManager::RemoveUIObj(DWORD dwKey)
{
	type_map_uibase::iterator mi = m_mapUI.find(dwKey);
	if(mi != m_mapUI.end())
	{
		type_vector_uibase::iterator vi = std::find(m_vecUI.begin(), m_vecUI.end(), (*mi).second);
		if(vi != m_vecUI.end())
		{
			m_vecUI.erase(vi);
#if ENABLE_UI_MANAGER_SORT_CACHE
			MarkUISortAllDirty();
#endif
		}
		m_mapUI.erase(mi);
	}
}

void SEASON3B::CNewUIManager::RemoveUIObj(CNewUIObj* pUIObj)
{
	type_map_uibase::iterator mi = m_mapUI.begin();
	for(; mi != m_mapUI.end(); mi++)
	{
		if((*mi).second == pUIObj)
		{
			m_mapUI.erase(mi);
			break;
		}
	}
		
	type_vector_uibase::iterator vi = std::find(m_vecUI.begin(), m_vecUI.end(), pUIObj);
	if(vi != m_vecUI.end())
	{
		m_vecUI.erase(vi);
#if ENABLE_UI_MANAGER_SORT_CACHE
		MarkUISortAllDirty();
#endif
	}
}

void SEASON3B::CNewUIManager::RemoveAllUIObjs()
{
#if defined(_DEBUG)
	
	{
		unsigned int uiUIManageCNT = m_mapUI.size();
		
		type_map_uibase::iterator mi = m_mapUI.begin();
		for( ; mi != m_mapUI.end(); ++mi )
		{
			DWORD dwKey = (*mi).first;
			CNewUIObj* pUIObj = (*mi).second;
			if( pUIObj != NULL )
			{
				__TraceF(TEXT("UIKEY(%d) : mapUI \n"), uiUIManageCNT, dwKey);
			}
		}
		
		type_vector_uibase::iterator vi = m_vecUI.begin();
		for( ; vi < m_vecUI.end(); ++vi )
		{
			CNewUIObj* pUIObj = (*vi);
			if( pUIObj != NULL )
			{
				__TraceF(TEXT("vecUI \n"), uiUIManageCNT);
			}
		}
	}

#endif // defined(_DEBUG)
	m_vecUI.clear();
	m_mapUI.clear();
#if ENABLE_UI_MANAGER_SORT_CACHE
	MarkUISortAllDirty();
#endif
}

CNewUIObj* SEASON3B::CNewUIManager::FindUIObj(DWORD dwKey)
{
	type_map_uibase::iterator mi = m_mapUI.find(dwKey);
	if(mi != m_mapUI.end())
		return (*mi).second;
	return NULL;
}

bool SEASON3B::CNewUIManager::UpdateMouseEvent()
{
	gInterface.interfaceLock = 0;

#if ENABLE_FRAME_TELEMETRY
	LARGE_INTEGER tTel;
	UIMgrTelTick(tTel);
#endif
	gInterface.m_Lua.Generic_Call("UpdateMouse", ">");
#if ENABLE_FRAME_TELEMETRY
	g_uiTelLuaMouseMs += UIMgrTelElapsedMs(tTel);
	UIMgrTelTick(tTel);			//. start of the C++ segment (sort gate + loop)
#endif

	if (gInterface.interfaceLock)
	{
		return 1;				//. Lua time already accumulated above; no C++ loop ran yet
	}

	m_pActiveMouseUIObj = NULL;

#if ENABLE_UI_MANAGER_SORT_CACHE
	if(g_bUISortDirtyDepthRev)
	{
		std::sort(m_vecUI.begin(), m_vecUI.end(), CompareLayerDepthReverse);
		g_bUISortDirtyDepthRev = false;
		g_bUISortDirtyKeyEvent = true;
		g_bUISortDirtyDepth = true;
	}
#else
	std::sort(m_vecUI.begin(), m_vecUI.end(), CompareLayerDepthReverse);
#endif // ENABLE_UI_MANAGER_SORT_CACHE
	
	type_vector_uibase::iterator vi = m_vecUI.begin();
	vi = m_vecUI.begin();
	for(; vi != m_vecUI.end(); vi++)
	{
		if((*vi)->IsVisible()) 
		{

			CNewUIObj *obj_backup = (*vi);
			bool bResult = (*vi)->UpdateMouseEvent();
			
			type_vector_uibase::iterator vi2 = std::find(m_vecUI.begin(), m_vecUI.end(), obj_backup);
			if( vi2 != m_vecUI.end() )
			{
				vi = vi2;
			}
			else
			{
				break;
			}

			if( bResult == false )
			{
				m_pActiveMouseUIObj = *vi;
#if ENABLE_FRAME_TELEMETRY
				g_uiTelCppUpdateMs += UIMgrTelElapsedMs(tTel);
#endif
				return false;
			}

		}
	}

#if ENABLE_FRAME_TELEMETRY
	g_uiTelCppUpdateMs += UIMgrTelElapsedMs(tTel);
#endif
	return true;
}

bool SEASON3B::CNewUIManager::UpdateKeyEvent()
{
	gInterface.interfaceLock = 0;

#if ENABLE_FRAME_TELEMETRY
	LARGE_INTEGER tTel;
	UIMgrTelTick(tTel);
#endif
	gInterface.m_Lua.Generic_Call("UpdateKey", ">");
#if ENABLE_FRAME_TELEMETRY
	g_uiTelLuaKeyMs += UIMgrTelElapsedMs(tTel);
	UIMgrTelTick(tTel);			//. start of the C++ segment (sort gate + loop)
#endif

	if (gInterface.interfaceLock)
	{
		return 1;				//. Lua time already accumulated above; no C++ loop ran yet
	}

	m_pActiveKeyUIObj = NULL;
#if ENABLE_UI_MANAGER_SORT_CACHE
	if(g_bUISortDirtyKeyEvent)
	{
		std::sort(m_vecUI.begin(), m_vecUI.end(), CompareKeyEventOrder);
		g_bUISortDirtyKeyEvent = false;
		g_bUISortDirtyDepthRev = true;
		g_bUISortDirtyDepth = true;
	}
#else
	std::sort(m_vecUI.begin(), m_vecUI.end(), CompareKeyEventOrder);
#endif // ENABLE_UI_MANAGER_SORT_CACHE
	
#if ENABLE_UI_KEY_GETFOCUS_HOIST
	HWND hWnd = GetFocus();			//. 8e: hoisted out of the loop - audit note inside the loop
#endif
	type_vector_uibase::iterator vi = m_vecUI.begin();
	for(; vi != m_vecUI.end(); vi++)
	{
		HWND hRelatedWnd = (*vi)->GetRelatedWnd();
		if(NULL == hRelatedWnd)
		{
			hRelatedWnd = g_hWnd;
		}

#if ENABLE_UI_KEY_GETFOCUS_HOIST
		//. 8e audit: no SetFocus/GiveFocus call is reachable from a window UpdateKeyEvent()
		//. handler on a path that returns true; every focus-changing branch (ChatInputBox
		//. F3/Enter/ESC, ESC-to-Hide handlers) returns false, aborting this loop on the
		//. same iteration. All other SetFocus/GiveFocus sites are legacy CUIMng, scene-init,
		//. mouse-handler, msgbox-creation or native WndProc paths - none runs inside this loop.
#else
		HWND hWnd = GetFocus();
#endif

		if((*vi)->IsEnabled() && hWnd == hRelatedWnd)
		{
			if(false == (*vi)->UpdateKeyEvent())
			{
				m_pActiveKeyUIObj = (*vi);
#if ENABLE_FRAME_TELEMETRY
				g_uiTelCppUpdateMs += UIMgrTelElapsedMs(tTel);
#endif
				return false;		//. stop calling UpdateKeyEvent functions
			}
		}
	}
#if ENABLE_FRAME_TELEMETRY
	g_uiTelCppUpdateMs += UIMgrTelElapsedMs(tTel);
#endif
	return true;
}

bool SEASON3B::CNewUIManager::Update()
{
#if ENABLE_FRAME_TELEMETRY
	LARGE_INTEGER tTel;
	UIMgrTelTick(tTel);
#endif
	gInterface.m_Lua.Generic_Call("UpdateProc", ">");
#if ENABLE_FRAME_TELEMETRY
	g_uiTelLuaProcMs += UIMgrTelElapsedMs(tTel);
	UIMgrTelTick(tTel);			//. start of the C++ segment (sort gate + loop)
#endif

#if ENABLE_UI_MANAGER_SORT_CACHE
	if(g_bUISortDirtyDepth)
	{
		std::sort(m_vecUI.begin(),m_vecUI.end(), CompareLayerDepth);
		g_bUISortDirtyDepth = false;
		g_bUISortDirtyDepthRev = true;
		g_bUISortDirtyKeyEvent = true;
	}
#else
	std::sort(m_vecUI.begin(),m_vecUI.end(), CompareLayerDepth);
#endif // ENABLE_UI_MANAGER_SORT_CACHE
	
	type_vector_uibase::iterator vi = m_vecUI.begin();
	for(; vi != m_vecUI.end(); vi++)
	{
		if((*vi)->IsEnabled()) 
		{
			if(false == (*vi)->Update())
			{
#if ENABLE_FRAME_TELEMETRY
				g_uiTelCppUpdateMs += UIMgrTelElapsedMs(tTel);
#endif
				return false;		//. stop calling Update functions
			}
		}
	}

#if ENABLE_FRAME_TELEMETRY
	g_uiTelCppUpdateMs += UIMgrTelElapsedMs(tTel);
#endif
	return true;
}

bool SEASON3B::CNewUIManager::Render()
{
#if ENABLE_FRAME_TELEMETRY
	LARGE_INTEGER tTel;
	UIMgrTelTick(tTel);
#endif
#if ENABLE_UI_MANAGER_SORT_CACHE
	if(g_bUISortDirtyDepth)
	{
		std::sort(m_vecUI.begin(),m_vecUI.end(), CompareLayerDepth);
		g_bUISortDirtyDepth = false;
		g_bUISortDirtyDepthRev = true;
		g_bUISortDirtyKeyEvent = true;
	}
#else
	std::sort(m_vecUI.begin(),m_vecUI.end(), CompareLayerDepth);
#endif // ENABLE_UI_MANAGER_SORT_CACHE
	
	type_vector_uibase::iterator vi = m_vecUI.begin();
	for(; vi != m_vecUI.end(); vi++)
	{
		if((*vi)->IsVisible()) 
		{
#if ENABLE_FRAME_TELEMETRY
			LARGE_INTEGER tWndTel;
			UIMgrTelTick(tWndTel);
			(*vi)->Render();
			UIMgrTop5Accum(*vi, UIMgrTelElapsedMs(tWndTel));
#else
			(*vi)->Render();
#endif
		}
	}

#if ENABLE_FRAME_TELEMETRY
	g_uiTelCppRenderMs += UIMgrTelElapsedMs(tTel);
	g_uiRenderFrames++;

	{
		LARGE_INTEGER tTop5Now;
		UIMgrTelTick(tTop5Now);
		if(!g_uiTop5LastOutReady || UIMgrTelElapsedMs(g_uiTop5LastOut) >= 1000.0)
		{
			char szTop5[512] = { 0 };
			int nLen = 0;
			int aiBest[5];
			bool abUsed[UI_TOP5_CAP] = { false };
			int nCnt = 0;

			for(int k = 0; k < 5; k++)
			{
				int iBest = -1;
				for(int i = 0; i < g_uiTop5Cnt; i++)
				{
					if(abUsed[i]) continue;
					if(iBest < 0 || g_uiTop5[i].msTotal > g_uiTop5[iBest].msTotal)
					{
						iBest = i;
					}
				}
				if(iBest < 0) break;
				abUsed[iBest] = true;
				aiBest[nCnt++] = iBest;
			}

			if(nCnt > 0 && g_uiRenderFrames > 0)
			{
				nLen += sprintf(szTop5 + nLen, "UI TOP5 ms:");
				for(int j = 0; j < nCnt; j++)
				{
					CNewUIObj* pWnd = g_uiTop5[aiBest[j]].pWnd;
					double dbAvg = g_uiTop5[aiBest[j]].msTotal / (double)g_uiRenderFrames;

					DWORD dwKey = 0;
					bool bFound = false;
					type_map_uibase::const_iterator mi = m_mapUI.begin();
					for(; mi != m_mapUI.end(); mi++)
					{
						if((*mi).second == pWnd)
						{
							dwKey = (*mi).first;
							bFound = true;
							break;
						}
					}

					if(bFound)
						nLen += sprintf(szTop5 + nLen, " [%u]=%.2f", dwKey, dbAvg);
					else
						nLen += sprintf(szTop5 + nLen, " [0x%08X]=%.2f", (unsigned int)(UINT_PTR)pWnd, dbAvg);
				}
				nLen += sprintf(szTop5 + nLen, "\n");
				OutputDebugStringA(szTop5);
			}

			UIMgrTop5Reset();			//. zero accumulators + frame counter
			g_uiTop5LastOut = tTop5Now;		//. restart this telemetry own 1 Hz window
			g_uiTop5LastOutReady = true;
		}
	}
#endif
	return true;
}

CNewUIObj* SEASON3B::CNewUIManager::GetActiveMouseUIObj()
{ 
	return m_pActiveMouseUIObj; 
}

CNewUIObj* SEASON3B::CNewUIManager::GetActiveKeyUIObj()
{ 
	return m_pActiveKeyUIObj; 
}

void SEASON3B::CNewUIManager::ResetActiveUIObj()
{
	m_pActiveMouseUIObj = NULL;
	m_pActiveKeyUIObj = NULL;
}

bool SEASON3B::CNewUIManager::IsInterfaceVisible(DWORD dwKey)
{
	CNewUIObj* pObj = FindUIObj(dwKey);
	if(NULL == pObj)
	{
		return false;
	}
	return pObj->IsVisible();
}

bool SEASON3B::CNewUIManager::IsInterfaceEnabled(DWORD dwKey)
{
	CNewUIObj* pObj = FindUIObj(dwKey);
	if(NULL == pObj)
		return false;
	return pObj->IsEnabled();
}

void SEASON3B::CNewUIManager::ShowInterface(DWORD dwKey, bool bShow/* = true*/)
{
	CNewUIObj* pObj = FindUIObj(dwKey);
	if(NULL != pObj)
		pObj->Show(bShow);
}

void SEASON3B::CNewUIManager::EnableInterface(DWORD dwKey, bool bEnable/* = true*/)
{
	CNewUIObj* pObj = FindUIObj(dwKey);
	if(NULL != pObj)
		pObj->Enable(bEnable);
}

void SEASON3B::CNewUIManager::ShowAllInterfaces(bool bShow/* = true*/)
{
	type_map_uibase::iterator mi = m_mapUI.begin();
	for(; mi != m_mapUI.end(); mi++)
		(*mi).second->Show(bShow);
}

void SEASON3B::CNewUIManager::EnableAllInterfaces(bool bEnable/* = true*/)
{
	type_map_uibase::iterator mi = m_mapUI.begin();
	for(; mi != m_mapUI.end(); mi++)
		(*mi).second->Show(bEnable);
}

bool SEASON3B::CNewUIManager::CompareLayerDepth(INewUIBase* pObj1,INewUIBase* pObj2)
{ 
	return pObj1->GetLayerDepth() < pObj2->GetLayerDepth(); 
}

bool SEASON3B::CNewUIManager::CompareLayerDepthReverse(INewUIBase* pObj1,INewUIBase* pObj2)
{ 
	return pObj1->GetLayerDepth() > pObj2->GetLayerDepth(); 
}

bool SEASON3B::CNewUIManager::CompareKeyEventOrder(INewUIBase* pObj1,INewUIBase* pObj2)
{
	return pObj1->GetKeyEventOrder() > pObj2->GetKeyEventOrder();
}

#ifdef PBG_MOD_STAMINA_UI
int SEASON3B::CNewUIManager::GetShowUICnt()
{
	int m_nShowUICnt=0;
	// 일부 특정 인터페이스가 몇개 열려있는지
	for(int i=INTERFACE_PARTY; i<INTERFACE_CHARACTER+1; ++i)
	{
		if(IsInterfaceVisible(i))
			m_nShowUICnt++;
	}
	return m_nShowUICnt;
}
#endif //PBG_MOD_STAMINA_UI
