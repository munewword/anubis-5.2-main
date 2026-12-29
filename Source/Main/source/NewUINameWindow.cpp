// NewUINameWindow.cpp: implementation of the CNewUINameWindow class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "NewUINameWindow.h"
#include "ZzzBmd.h"
#include "ZzzObject.h"
#include "ZzzCharacter.h"
#include "ZzzInterface.h"
#include "ZzzInventory.h"
#include "UIControls.h"
#include "CSChaosCastle.h"
#include "PersonalShopTitleImp.h"
#include "MatchEvent.h"
#include "MapManager.h"
#include "Interfaces.h"

using namespace SEASON3B;

// [8h] WIN51 name-window sub-telemetry (diagnosis only; macro=0 -> baseline).
#ifndef ENABLE_UI_WIN51_SUBTELEMETRY
#define ENABLE_UI_WIN51_SUBTELEMETRY 0
#endif
#if ENABLE_UI_WIN51_SUBTELEMETRY
static LARGE_INTEGER g_win51SubFreq;
static LARGE_INTEGER g_win51SubLast;
static int g_win51SubFreqInit = 0;
static double g_win51SubName = 0.0;
static double g_win51SubTimes = 0.0;
static double g_win51SubMatch = 0.0;
static double g_win51SubBool = 0.0;
static double g_win51SubShop = 0.0;
static double g_win51SubLua = 0.0;
static double g_win51SubTotal = 0.0;
static int g_win51SubFrames = 0;

static double Win51SubElapsedMs(const LARGE_INTEGER& t0, const LARGE_INTEGER& t1)
{
	if (g_win51SubFreq.QuadPart <= 0)
		return 0.0;
	return (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_win51SubFreq.QuadPart;
}
#endif
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

SEASON3B::CNewUINameWindow::CNewUINameWindow()
{
	m_pNewUIMng = NULL;
	m_Pos.x = m_Pos.y = 0;

	m_bShowItemName = false;
}

SEASON3B::CNewUINameWindow::~CNewUINameWindow()
{
	Release();
}

bool SEASON3B::CNewUINameWindow::Create(CNewUIManager* pNewUIMng, int x, int y)
{
	if (NULL == pNewUIMng)
		return false;

	m_pNewUIMng = pNewUIMng;
	m_pNewUIMng->AddUIObj(SEASON3B::INTERFACE_NAME_WINDOW, this);

	SetPos(x, y);

	Show(true);

	return true;
}

void SEASON3B::CNewUINameWindow::Release()
{
	if(m_pNewUIMng)
	{
		m_pNewUIMng->RemoveUIObj( this );
		m_pNewUIMng = NULL;
	}
}
		
void SEASON3B::CNewUINameWindow::SetPos(int x, int y)
{
	m_Pos.x = x;
	m_Pos.y = y;
}

bool SEASON3B::CNewUINameWindow::UpdateMouseEvent()
{
	return true;
}

bool SEASON3B::CNewUINameWindow::UpdateKeyEvent()
{
	if(SEASON3B::IsPress(VK_MENU) == true)
	{
		m_bShowItemName = !m_bShowItemName;
	}

	return true;
}

bool SEASON3B::CNewUINameWindow::Update()
{
	return true;
}

bool SEASON3B::CNewUINameWindow::Render()
{
#if ENABLE_UI_WIN51_SUBTELEMETRY
	LARGE_INTEGER tWin51Sub0, tWin51SubA, tWin51SubB;
	if (!g_win51SubFreqInit)
	{
		g_win51SubFreqInit = 1;
		QueryPerformanceFrequency(&g_win51SubFreq);
		QueryPerformanceCounter(&g_win51SubLast);
	}
	QueryPerformanceCounter(&tWin51Sub0);
	tWin51SubA = tWin51Sub0;
#endif

	EnableAlphaTest();

	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

	RenderName();
#if ENABLE_UI_WIN51_SUBTELEMETRY
	QueryPerformanceCounter(&tWin51SubB);
	g_win51SubName += Win51SubElapsedMs(tWin51SubA, tWin51SubB);
	tWin51SubA = tWin51SubB;
#endif

    RenderTimes();
#if ENABLE_UI_WIN51_SUBTELEMETRY
	QueryPerformanceCounter(&tWin51SubB);
	g_win51SubTimes += Win51SubElapsedMs(tWin51SubA, tWin51SubB);
	tWin51SubA = tWin51SubB;
#endif

    matchEvent::RenderMatchTimes ();
#if ENABLE_UI_WIN51_SUBTELEMETRY
	QueryPerformanceCounter(&tWin51SubB);
	g_win51SubMatch += Win51SubElapsedMs(tWin51SubA, tWin51SubB);
	tWin51SubA = tWin51SubB;
#endif

    RenderBooleans();
#if ENABLE_UI_WIN51_SUBTELEMETRY
	QueryPerformanceCounter(&tWin51SubB);
	g_win51SubBool += Win51SubElapsedMs(tWin51SubA, tWin51SubB);
	tWin51SubA = tWin51SubB;
#endif

	DrawPersonalShopTitleImp();
#if ENABLE_UI_WIN51_SUBTELEMETRY
	QueryPerformanceCounter(&tWin51SubB);
	g_win51SubShop += Win51SubElapsedMs(tWin51SubA, tWin51SubB);
	tWin51SubA = tWin51SubB;
#endif

	DisableAlphaBlend();

	if (SceneFlag == MAIN_SCENE)
	{
		gInterface.m_Lua.Generic_Call("BeforeMainProc", ">");
	}
#if ENABLE_UI_WIN51_SUBTELEMETRY
	QueryPerformanceCounter(&tWin51SubB);
	g_win51SubLua += Win51SubElapsedMs(tWin51SubA, tWin51SubB);
	g_win51SubTotal += Win51SubElapsedMs(tWin51Sub0, tWin51SubB);
	g_win51SubFrames++;
	if (tWin51SubB.QuadPart - g_win51SubLast.QuadPart >= g_win51SubFreq.QuadPart)
	{
		const double inv = g_win51SubFrames > 0 ? 1.0 / (double)g_win51SubFrames : 0.0;
		char szWin51SubBuf[256];
		sprintf(szWin51SubBuf, "WIN51 SUB ms: Name %.2f | Times %.2f | Match %.2f | Booleans %.2f | Shop %.2f | Lua %.2f | Total %.2f | f %d",
			g_win51SubName * inv, g_win51SubTimes * inv, g_win51SubMatch * inv, g_win51SubBool * inv,
			g_win51SubShop * inv, g_win51SubLua * inv, g_win51SubTotal * inv, g_win51SubFrames);
		OutputDebugStringA(szWin51SubBuf);
		OutputDebugStringA("\n");
		g_win51SubName = 0.0;
		g_win51SubTimes = 0.0;
		g_win51SubMatch = 0.0;
		g_win51SubBool = 0.0;
		g_win51SubShop = 0.0;
		g_win51SubLua = 0.0;
		g_win51SubTotal = 0.0;
		g_win51SubFrames = 0;
		g_win51SubLast = tWin51SubB;
	}
#endif

	return true;
}

void SEASON3B::CNewUINameWindow::RenderName()
{
	if(g_bGMObservation == true)
	{
		for(int i=0; i<MAX_CHARACTERS_CLIENT; i++)
		{
			CHARACTER *c = &CharactersClient[i];
			OBJECT *o = &c->Object;
			if(o->Live && o->Kind == KIND_PLAYER)
			{
				if(IsShopTitleVisible(c) == false)
				{
					CreateChat(c->ID,"",c);
				}
			}
		}
	}
	
#ifndef GUILD_WAR_EVENT
    if(gMapManager.InChaosCastle() == true)
    {
        if(FindText(Hero->ID, "webzen") == false)
        {
            if(SelectedNpc != -1 || SelectedCharacter != -1 )
			{
				return;
			}
        }
    }
#endif//GUILD_WAR_EVENT

	if(SelectedItem != -1 || SelectedNpc != -1 || SelectedCharacter != -1)
	{
		if(SelectedNpc != -1)
		{
			CHARACTER *c = &CharactersClient[SelectedNpc];
			OBJECT *o = &c->Object;
			CreateChat(c->ID,"",c);
		}
		else if(SelectedCharacter != -1)
		{
			CHARACTER *c = &CharactersClient[SelectedCharacter];

				OBJECT *o = &c->Object;
				if(o->Kind == KIND_MONSTER)
				{
					//g_pRenderText->SetTextColor(255, 230, 200, 255);
					//g_pRenderText->SetBgColor(100, 0, 0, 255);
					//g_pRenderText->RenderText(setPosCenterX(0), 2, c->ID, 0 ,0, RT3_WRITE_CENTER);
				}
				else
#ifdef ASG_ADD_GENS_SYSTEM
#ifndef PBG_MOD_STRIFE_GENSMARKRENDER
				if (!::IsStrifeMap(World) || Hero->m_byGensInfluence == c->m_byGensInfluence)
#endif //PBG_MOD_STRIFE_GENSMARKRENDER
#endif	// ASG_ADD_GENS_SYSTEM
				{
					if(IsShopTitleVisible(c) == false)
					{
						CreateChat(c->ID,"",c);
					}
				}
		}
		else if(SelectedItem != -1)
		{
			if (SEASON3B::IsRepeat(VK_SHIFT))
			{
				ItemConvert(&Items[SelectedItem].Item, Items[SelectedItem].Item.Level, Items[SelectedItem].Item.Option1, Items[SelectedItem].Item.ExtOption);
				RenderItemInfo(MouseX, MouseY, &Items[SelectedItem].Item, false);
			}
			else
			{
				RenderItemName(SelectedItem, &Items[SelectedItem].Object, Items[SelectedItem].Item.Level, Items[SelectedItem].Item.Option1, Items[SelectedItem].Item.ExtOption, false);
			}
		}
	}

	if(m_bShowItemName || SEASON3B::IsRepeat(VK_MENU))
	{
		for(int i=0;i<MAX_ITEMS;i++)
		{
			OBJECT *o = &Items[i].Object;
			if(o->Live)
			{
				if(o->Visible && i!=SelectedItem)
				{
					RenderItemName(i,o,Items[i].Item.Level,Items[i].Item.Option1,Items[i].Item.ExtOption,true);
				}
			}
		}
	}	
}

float SEASON3B::CNewUINameWindow::GetLayerDepth()
{
	return 1.0f;
}

