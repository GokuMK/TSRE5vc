#include "LuaDocumentElementInstancer.h"
#include "LuaEventListenerInstancer.h"
#include "LuaPlugin.h"
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Lua/Interpreter.h>
#include <RmlUi/Lua/LuaType.h>
#include <cstring>

namespace Rml {
namespace Lua {

static int ErrorHandler(lua_State* L)
{
	const char* msg = lua_tostring(L, 1);
	if (msg == NULL)
	{
		if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING)
			return 1;
		else
			msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
	}
	luaL_traceback(L, L, msg, 1);
	return 1;
}

static bool LuaCall(lua_State* L, int nargs, int nresults)
{
	int errfunc = -2 - nargs;
	lua_pushcfunction(L, ErrorHandler);
	lua_insert(L, errfunc);
	if (lua_pcall(L, nargs, nresults, errfunc) != LUA_OK)
	{
		Log::Message(Log::LT_WARNING, "%s", lua_tostring(L, -1));
		lua_pop(L, 2);
		return false;
	}
	lua_remove(L, -1 - nresults);
	return true;
}

lua_State* Interpreter::GetLuaState()
{
	return LuaPlugin::GetLuaState();
}

// TSRE (task scripting 13): the documents' environments in the registry, by
// document (light userdata).
static char environmentsKey;

void Interpreter::SetDocumentEnvironment(ElementDocument* document, int index)
{
	lua_State* L = GetLuaState();
	if (L == nullptr || document == nullptr || !lua_isfunction(L, index))
		return;
	const int function = lua_absindex(L, index);
	// Its _ENV: a main chunk's first upvalue, a function's by name.
	int upvalue = 0;
	for (int i = 1;; ++i)
	{
		const char* name = lua_getupvalue(L, function, i);
		if (name == nullptr)
			break;
		lua_pop(L, 1);
		if (strcmp(name, "_ENV") == 0)
		{
			upvalue = i;
			break;
		}
	}
	if (upvalue == 0)
		return;
	lua_rawgetp(L, LUA_REGISTRYINDEX, &environmentsKey);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_rawsetp(L, LUA_REGISTRYINDEX, &environmentsKey);
	}
	lua_rawgetp(L, -1, document);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_createtable(L, 0, 1);
		lua_pushglobaltable(L);
		lua_setfield(L, -2, "__index");
		lua_setmetatable(L, -2);
		lua_pushvalue(L, -1);
		lua_rawsetp(L, -3, document);
	}
	lua_remove(L, -2);
	if (lua_setupvalue(L, function, upvalue) == nullptr)
		lua_pop(L, 1);
}

void Interpreter::ReleaseDocumentEnvironment(ElementDocument* document)
{
	lua_State* L = GetLuaState();
	if (L == nullptr || document == nullptr)
		return;
	lua_rawgetp(L, LUA_REGISTRYINDEX, &environmentsKey);
	if (lua_istable(L, -1))
	{
		lua_pushnil(L);
		lua_rawsetp(L, -2, document);
	}
	lua_pop(L, 1);
}

bool Interpreter::LoadFile(const String& file, ElementDocument* document)
{
	lua_State* L = GetLuaState();

	// use the file interface to get the contents of the script
	FileInterface* file_interface = GetFileInterface();
	FileHandle handle = file_interface->Open(file);
	if (handle == 0)
	{
		Log::Message(Log::LT_WARNING, "LoadFile: Unable to open file: %s", file.c_str());
		return false;
	}

	size_t size = file_interface->Length(handle);
	if (size == 0)
	{
		Log::Message(Log::LT_WARNING, "LoadFile: File is 0 bytes in size: %s", file.c_str());
		return false;
	}
	UniquePtr<char[]> file_contents(new char[size]);
	file_interface->Read(file_contents.get(), size, handle);
	file_interface->Close(handle);

	if (luaL_loadbuffer(L, file_contents.get(), size, ("@" + file).c_str()) != 0)
	{
		Log::Message(Log::LT_WARNING, "%s", lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	SetDocumentEnvironment(document); // TSRE (task scripting 13)
	return LuaCall(L, 0, 0);
	;
}

bool Interpreter::DoString(const String& code, const String& name, ElementDocument* document)
{
	lua_State* L = GetLuaState();
	if (!LoadString(code, name))
		return false;
	SetDocumentEnvironment(document); // TSRE (task scripting 13)
	return LuaCall(L, 0, 0);
}

bool Interpreter::LoadString(const String& code, const String& name)
{
	lua_State* L = GetLuaState();

	if (luaL_loadbuffer(L, code.c_str(), code.length(), name.c_str()) != 0)
	{
		Log::Message(Log::LT_WARNING, "%s", lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	return true;
}

void Interpreter::BeginCall(int funRef)
{
	lua_State* L = GetLuaState();

	lua_settop(L, 0); // empty stack
	// lua_getref(g_L,funRef);
	lua_rawgeti(L, LUA_REGISTRYINDEX, (int)funRef);
}

bool Interpreter::ExecuteCall(int params, int res)
{
	lua_State* L = GetLuaState();
	return LuaCall(L, params, res);
}

void Interpreter::EndCall(int res)
{
	lua_State* L = GetLuaState();
	lua_pop(L, res);
}

} // namespace Lua
} // namespace Rml
