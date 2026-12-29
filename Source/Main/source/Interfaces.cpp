#include "stdafx.h"
#include "Interfaces.h"
#include "LuaSocket.h"
#include "LuaCharacter.h"
#include "LuaConfig.h"

CInterface gInterface;

CInterface::CInterface() : m_Lua() 
{
	this->interfaceLock = 0;
}

CInterface::~CInterface() 
{

}

void CInterface::Init()
{
#if ENABLE_CLIENT_LUA
	gSocket.SetGlobalFunctions(this->m_Lua.GetState());

	m_LuaGlobal.RegisterGlobal(this->m_Lua.GetState());

	m_LuaInterface.RegisterInterface(this->m_Lua.GetState());

	m_LuaCharacter.RegisterLuaCharacter(this->m_Lua.GetState());

	m_LuaUser.RegisterLuaUser(this->m_Lua.GetState());

	m_LoadImage.SetFunctions(this->m_Lua.GetState());

	this->m_Lua.DoFile("Data//Lua//Controller//Interface.lua");
#endif
}

void CInterface::RestartLua()
{
#if ENABLE_CLIENT_LUA
	this->m_Lua.CloseLua();

	this->m_Lua.RegisterLua();

	this->m_LuaInterface.RegisterInterface(this->m_Lua.GetState());

	this->m_LuaGlobal.RegisterGlobal(this->m_Lua.GetState());

	this->m_LuaUser.RegisterLuaUser(this->m_Lua.GetState());

	this->m_LuaCharacter.RegisterLuaCharacter(this->m_Lua.GetState());

	gSocket.SetGlobalFunctions(this->m_Lua.GetState());

	this->m_Lua.DoFile("Data\\Lua\\Controller\\Interface.lua");
#endif
}