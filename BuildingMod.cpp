#include "BuildingMod.h"
#include "BuildNetwork/BuildNetwork.h"

static void TeclasMoveis(BuildingMod* m, cube::Game* g, BYTE* k);

#define BLOCK_BREAK_WAIT_TIME 150
#define BLOCK_PICK_WAIT_TIME 250
#define BLOCK_PLACE_WAIT_TIME 150

#define MOD_DIR "Mods\\BuildingMod\\"
#define CONFIG_DIR MOD_DIR "config\\"
#define BUILDTOGGLE_CONFIG CONFIG_DIR "buildToggle"

struct VoxelColor { uint8_t r, g, b; };
struct ModeloCub { std::wstring nome; uint32_t sx, sy, sz; std::vector<VoxelColor> vox; };
struct BlocoSalvo { LongVector3 pos; cube::Block ant; };
struct MovelNoMapa { std::vector<BlocoSalvo> blocos; };

static std::vector<ModeloCub> g_moveis;
static std::vector<MovelNoMapa> g_colocados;
static bool g_on = false;
static int g_slot = 0, g_pag = 0, g_rot = 0, g_esc = 1;
static DWORD g_tick = 0;

static void CarregarSprites() {
	g_moveis.clear();
	if (!std::filesystem::exists("sprites")) return;
	for (const auto& e : std::filesystem::directory_iterator("sprites")) {
		if (e.path().extension() == ".cub") {
			std::ifstream f(e.path(), std::ios::binary);
			if (!f) continue;
			ModeloCub m;
			m.nome = e.path().filename().wstring();
			f.read((char*)&m.sx, 4);
			f.read((char*)&m.sy, 4);
			f.read((char*)&m.sz, 4);
			size_t t = (size_t)m.sx * m.sy * m.sz;
			if (!t || t > 1000000) continue;
			m.vox.resize(t);
			f.read((char*)m.vox.data(), t * 3);
			g_moveis.push_back(m);
		}
	}
}

void BuildingMod::PrintMessagePrefix() {
	game->PrintMessage(L"[");
	game->PrintMessage(L"Building Mod", 135, 206, 250);
	game->PrintMessage(L"] ");
}

void BuildingMod::ToggleBuildMode() {
	buildMode = !buildMode;
	buildWindow->SetBuildMode(buildMode);

	PrintMessagePrefix();
	game->PrintMessage(L"Building ");
	if (buildMode) {
		game->PrintMessage(L"enabled", 70, 255, 70);
	}
	else {
		game->PrintMessage(L"disabled", 255, 70, 70);
	}
	game->PrintMessage(L".\n");
}

bool BuildingMod::InBuildMode() {
	return buildMode;
}

void BuildingMod::SelectBlock(cube::Block block, bool verbose) {
	currentBlock = block;
	buildWindow->UpdateBlockState(block);
	if (verbose) {
		u8 r, g, b;
		cube::Block::Type type;
		r = block.red;
		g = block.green;
		b = block.blue;
		type = block.type;
		PrintMessagePrefix();
		wchar_t response[256];
		if (type == cube::Block::Water) {
			game->PrintMessage(L"Selected water block.\n", 135, 206, 250);
		}
		else if (type == cube::Block::Wet) {
			game->PrintMessage(L"Selected ", r, g, b);
			game->PrintMessage(L"wet", 135, 206, 250);
			swprintf(response, L" block color %u %u %u.\n", r, g, b);
			game->PrintMessage(response, r, g, b);
		}
		else {
			swprintf(response, L"Selected block color %u %u %u.\n", r, g, b);
			game->PrintMessage(response, r, g, b);
		}
	}
}

void BuildingMod::SetBlockColor(cube::Block block, bool verbose) {
	cube::Block newBlock = currentBlock;
	newBlock.red = block.red;
	newBlock.green = block.green;
	newBlock.blue = block.blue;
	SelectBlock(newBlock, verbose);
}

bool BuildingMod::CanBuildUnderwater() {
	return buildUnderwater;
}

void BuildingMod::ToggleUnderwaterBuilding() {
	buildUnderwater = !buildUnderwater;
}

bool BuildingMod::ReadyToBreak() {
	SYSTEMTIME currentTime;
	GetSystemTime(&currentTime);
	u64 currentMS = (currentTime.wSecond * 1000) + currentTime.wMilliseconds;
	u64 breakMS = (lastBreakTime.wSecond * 1000) + lastBreakTime.wMilliseconds;

	return (currentMS - breakMS) > BLOCK_BREAK_WAIT_TIME;
}

void BuildingMod::BreakAction() {
	GetSystemTime(&lastBreakTime);

	EnterCriticalSection(&game->world->zones_critical_section);
	LongVector3 hitLocation;
	if (game->TraceCrosshairToBlock(reachRange, false, &hitLocation, buildUnderwater)) {
		if (g_on && !g_colocados.empty()) {
			for (int i = (int)g_colocados.size() - 1; i >= 0; --i) {
				bool hit = false;
				for (const auto& b : g_colocados[i].blocos) {
					if (std::abs(b.pos.x - hitLocation.x) <= 2 && std::abs(b.pos.y - hitLocation.y) <= 2 && std::abs(b.pos.z - hitLocation.z) <= 2) {
						hit = true;
						break;
					}
				}
				if (hit) {
					std::vector<std::pair<cube::Block, LongVector3>> rest;
					for (const auto& b : g_colocados[i].blocos) rest.push_back({ b.ant, b.pos });
					QueueBlocks(rest);
					g_colocados.erase(g_colocados.begin() + i);
					LeaveCriticalSection(&game->world->zones_critical_section);
					return;
				}
			}
		}

		cube::Block airBlock;
		airBlock.red = 255;
		airBlock.green = 255;
		airBlock.blue = 255;
		airBlock.type = cube::Block::Type::Air;
		airBlock.breakable = 0;
		buildNetwork->SendSingleBlockUpdate(game->client.host_steam_id, hitLocation, airBlock, false);
	}
	LeaveCriticalSection(&game->world->zones_critical_section);
}

bool BuildingMod::ReadyToPlace() {
	SYSTEMTIME currentTime;
	GetSystemTime(&currentTime);
	u64 currentMS = (currentTime.wSecond * 1000) + currentTime.wMilliseconds;
	u64 placeMS = (lastPlacementTime.wSecond * 1000) + lastPlacementTime.wMilliseconds;

	return (currentMS - placeMS) > BLOCK_PLACE_WAIT_TIME;
}

void BuildingMod::PlaceAction() {
	GetSystemTime(&lastPlacementTime);

	EnterCriticalSection(&game->world->zones_critical_section);
	LongVector3 hitLocation;
	if (game->TraceCrosshairToBlock(reachRange, true, &hitLocation, buildUnderwater)) {
		if (g_on && !g_moveis.empty()) {
			int idx = g_pag * 9 + g_slot;
			if (idx >= (int)g_moveis.size()) idx = (int)g_moveis.size() - 1;
			const ModeloCub& m = g_moveis[idx];
			std::vector<std::pair<cube::Block, LongVector3>> b;
			MovelNoMapa inst;

			for (uint32_t z = 0; z < m.sz; ++z) {
				for (uint32_t y = 0; y < m.sy; ++y) {
					for (uint32_t x = 0; x < m.sx; ++x) {
						VoxelColor c = m.vox[x + y * m.sx + z * m.sx * m.sy];
						if (!c.r && !c.g && !c.b) continue;
						int lx = (int)x - (int)m.sx / 2, ly = (int)y - (int)m.sy / 2, rx = lx, ry = ly;
						if (g_rot == 1) { rx = -ly; ry = lx; }
						else if (g_rot == 2) { rx = -lx; ry = -ly; }
						else if (g_rot == 3) { rx = ly; ry = -lx; }

						for (int sz = 0; sz < g_esc; ++sz) {
							for (int sy = 0; sy < g_esc; ++sy) {
								for (int sx = 0; sx < g_esc; ++sx) {
									LongVector3 p(hitLocation.x + rx * g_esc + sx, hitLocation.y + ry * g_esc + sy, hitLocation.z + z * g_esc + sz);
									inst.blocos.push_back({ p, game->world->GetBlockInterpolated(p) });
									cube::Block blk;
									blk.red = c.r; blk.green = c.g; blk.blue = c.b;
									blk.type = cube::Block::Type::Solid; blk.breakable = 1;
									b.push_back({ blk, p });
								}
							}
						}
					}
				}
			}

			if (!b.empty()) {
				QueueBlocks(b);
				g_colocados.push_back(inst);
			}
		}
		else {
			buildNetwork->SendSingleBlockUpdate(game->client.host_steam_id, hitLocation, currentBlock, false);
		}
	}
	LeaveCriticalSection(&game->world->zones_critical_section);
}

bool BuildingMod::ReadyToPick() {
	SYSTEMTIME currentTime;
	GetSystemTime(&currentTime);
	u64 currentMS = (currentTime.wSecond * 1000) + currentTime.wMilliseconds;
	u64 pickMS = (lastPickTime.wSecond * 1000) + lastPickTime.wMilliseconds;

	return (currentMS - pickMS) > BLOCK_PICK_WAIT_TIME;
}

void BuildingMod::PickAction() {
	GetSystemTime(&lastPickTime);

	EnterCriticalSection(&game->world->zones_critical_section);
	LongVector3 hitLocation;
	if (game->TraceCrosshairToBlock(reachRange, false, &hitLocation)) {
		cube::Block hitBlock = game->world->GetBlockInterpolated(hitLocation);
		if (hitBlock.type != cube::Block::Air) {
			SelectBlock(hitBlock);
		}
	}
	LeaveCriticalSection(&game->world->zones_critical_section);
}

bool BuildingMod::InOtherGUI() {
	cube::GUI* gui = &game->gui;
	plasma::Node* nodes[] = {
		gui->startmenu_node,
		gui->character_selection_node,
		gui->character_creation_node,
		gui->world_selection_node,
		gui->world_creation_node,
		gui->equipment_inventory_widget->node,
		gui->crafting_inventory_widget->node,
		gui->multiplayer_widget->node,
		gui->vendor_inventory_widget->node,
		gui->adaption_widget->node,
		gui->voxel_widget->node,
		gui->enchant_widget->node,
		gui->question_widget->node,
		gui->system_widget->node,
		gui->controls_widget->node,
		gui->options_widget->node
	};

	for (plasma::Node* node : nodes) {
		if (!node) continue;
		auto data = &node->display->visibility.data;
		auto frame = node->display->visibility.current_frame;

		if (data->at(frame)) {
			return true;
		}
	}

	if (gui->chat_widget->typebox_active) return true;
	if (gui->map_open) return true;
	if (gui->esc_menu_displayed) return true;

	return false;
}

void BuildingMod::PrintBlockInfo() {
	PrintMessagePrefix();
	wchar_t msg[256];
	swprintf(msg, L"R: %02X; G: %02X; B: %02X, Unk: %02X, type: %02X, breakable: %02X\n",
		currentBlock.red, currentBlock.green, currentBlock.blue, currentBlock.field_3, currentBlock.type, currentBlock.breakable);
	game->PrintMessage(msg);
}

cube::Block BuildingMod::GetCurrentBlock() {
	return currentBlock;
}

void BuildingMod::QueueBlock(cube::Block& block, LongVector3& position) {
	IntVector2 chunkPosition(pydiv(position.x, cube::BLOCKS_PER_ZONE), pydiv(position.y, cube::BLOCKS_PER_ZONE));
	cube::Zone* zone = game->world->GetZone(chunkPosition);
	if (!zone) return;
	chunkUpdatesMtx.lock();
	zone->chunk.Remesh();
	chunkUpdates.push_back(ChunkUpdate(block, position));
	chunkUpdatesMtx.unlock();
}

void BuildingMod::PlaceSingleBlock(cube::Block& block, LongVector3& position) {
	LongVector3 soundPos = position * cube::DOTS_PER_BLOCK;
	cube::Block::Type blockType = block.type;

	if (block.type == cube::Block::Air) {
		blockType = game->world->GetBlockInterpolated(position).type;
	}

	switch (blockType) {
		case cube::Block::Wet: {
			cube::GetGame()->PlaySoundEffect(cube::Game::sound_arrow_destroy, soundPos, 0.10, ((float)rand() / RAND_MAX) + 1.0);
		}
		case cube::Block::Water: {
			cube::Game::SoundEffect choices[] = { cube::Game::sound_step_water, cube::Game::sound_step_water2, cube::Game::sound_step_water3 };
			cube::Game::SoundEffect choice = choices[rand() % (sizeof(choices) / sizeof(*choices))];
			cube::GetGame()->PlaySoundEffect(choice, soundPos, 0.20, ((float)rand() / RAND_MAX) + 1.0);
			break;
		}
case cube::Block::Lava: {
cube::GetGame()->PlaySoundEffect(cube::Game::sound_step_water, soundPos, 0.20, ((float)rand() / RAND_MAX) / 3 + 0.3);
cube::GetGame()->PlaySoundEffect(cube::Game::sound_fireball, soundPos, 0.05, ((float)rand() / RAND_MAX) + 1.0);
break;
}
case cube::Block::Poison: {
cube::GetGame()->PlaySoundEffect(cube::Game::sound_step_water, soundPos, 0.30, ((float)rand() / RAND_MAX) / 4 + 0.2);
break;
}
case cube::Block::Air: {
break;
}
default: {
cube::GetGame()->PlaySoundEffect(cube::Game::sound_arrow_destroy, soundPos, 0.15, ((float)rand() / RAND_MAX) + 1.0);
break;
}
}
QueueBlock(block, position);
}
void BuildingMod::QueueBlocks(std::vector<std::pair<cube::Block, LongVector3>> blocks) {
chunkUpdatesMtx.lock();
for (auto& p : blocks) {
cube::Block& block = p.first;
LongVector3& position = p.second;
IntVector2 chunkPosition(pydiv(position.x, cube::BLOCKS_PER_ZONE), pydiv(position.y, cube::BLOCKS_PER_ZONE));
cube::Zone* zone = game->world->GetZone(chunkPosition);
if (!zone) continue;
chunkUpdates.push_back(ChunkUpdate(block, position));
zone->chunk.Remesh();
}
chunkUpdatesMtx.unlock();
}
void BuildingMod::ReloadZonesIfNeeded() {
static bool firstTime = true;
if (oldHostSteamID != game->client.host_steam_id) {
oldHostSteamID = game->client.host_steam_id;
if (!firstTime) {
cube::World* world = game->world;
EnterCriticalSection(&world->zones_critical_section);
EnterCriticalSection(&world->zones_mesh_critical_section);
std::vectorcube::Zone** zones = new std::vectorcube::Zone*();
for (auto pair : world->zones) {
cube::Zone* zone = pair.second;
zones->push_back(zone);
}
world->zones.clear();
LeaveCriticalSection(&world->zones_mesh_critical_section);
LeaveCriticalSection(&world->zones_critical_section);
std::thread(
[](std::vectorcube::Zone** zones) {
Sleep(4000);
for (cube::Zone* zone : *zones) {
delete zone;
}
delete zones;
},
zones).detach();
}
firstTime = false;
chunkUpdatesMtx.lock();
chunkUpdates.clear();
chunkUpdatesMtx.unlock();
PrintMessagePrefix();
game->PrintMessage(L"All chunks are currently being updated. Block updates will be slow until this process is finished.\n");
}
}
ZoneSaver::WorldContainer* BuildingMod::GetWorldContainer() {
return &this->worldContainer;
}
void BuildingMod::PlayGUISelectNoise() {
game->PlaySoundEffect(cube::Game::sound_menu_select, 1.0, 0.8);
}
DButton* BuildingMod::GetBuildButton() {
return &buildButton;
}
void BuildingMod::LoadButtonConfig() {
CreateDirectory(MOD_DIR, NULL);
CreateDirectory(CONFIG_DIR, NULL);
std::ifstream file(BUILDTOGGLE_CONFIG, std::ios::in | std::ios::binary | std::ios::ate);
if (file.is_open()) {
size_t fsize = file.tellg();
if (fsize == sizeof(buildButton.diKey)) {
file.seekg(0, std::ios::beg);
file.read((char*)&buildButton.diKey, fsize);
}
file.close();
}
SaveButtonConfig();
}
void BuildingMod::SaveButtonConfig() {
CreateDirectory(MOD_DIR, NULL);
CreateDirectory(CONFIG_DIR, NULL);
std::ofstream file;
file.open(BUILDTOGGLE_CONFIG, std::ios::out | std::ios::binary);
file.write((char*)&buildButton.diKey, sizeof(buildButton.diKey));
file.close();
}
void BuildingMod::Initialize() {
GetSystemTime(&lastPlacementTime);
GetSystemTime(&lastBreakTime);
GetSystemTime(&lastPickTime);
currentBlock.red = 255;
currentBlock.green = 255;
currentBlock.blue = 255;
currentBlock.type = cube::Block::Type::Solid;
buildWindow = new BuildWindow(this);
buildNetwork = new BuildNetwork(this);
LoadButtonConfig();
CarregarSprites();
}
void BuildingMod::OnGameTick(cube::Game* game) {
this->game = game;
buildNetwork->Process();
ReloadZonesIfNeeded();
}
void BuildingMod::OnGetKeyboardState(BYTE* diKeys) {
buildWindow->OnGetKeyboardState(diKeys);
buildButton.Update(diKeys);
if (buildButton.Pressed()) {
ToggleBuildMode();
}
if (InOtherGUI() || (GetTickCount() - g_tick < 220)) return;
if (diKeys[DIK_B] & 0x80) {
g_tick = GetTickCount();
g_on = !g_on;
if (g_on) {
if (!buildMode) ToggleBuildMode();
CarregarSprites();
if (game) game->PrintMessage(L"[Moveis] ON (Aperte V para listar)\n", 70, 255, 70);
}
else if (game) {
game->PrintMessage(L"[Moveis] OFF\n", 255, 70, 70);
}
}
else if (diKeys[DIK_V] & 0x80) {
g_tick = GetTickCount();
if (!buildMode) ToggleBuildMode();
g_on = true;
CarregarSprites();
if (game && !g_moveis.empty()) {
int pags = ((int)g_moveis.size() + 8) / 9;
if (g_pag >= pags) g_pag = 0;
wchar_t h[128];
swprintf(h, L"=== SPRITES (Pag %d/%d) ===\n", g_pag + 1, pags);
game->PrintMessage(h, 135, 206, 250);
for (int i = 0; i < 9 && (g_pag * 9 + i) < (int)g_moveis.size(); ++i) {
wchar_t l[256];
swprintf(l, L" [%d] %s\n", i + 1, g_moveis[g_pag * 9 + i].nome.c_str());
game->PrintMessage(l, 220, 220, 220);
}
}
}
else if (g_on && !g_moveis.empty()) {
for (int i = 0; i < 9; ++i) {
if (diKeys[0x02 + i] & 0x80) {
g_slot = i;
g_tick = GetTickCount();
if (game) game->PrintMessage(L"[Moveis] Slot alterado\n", 255, 230, 120);
}
}
int pags = ((int)g_moveis.size() + 8) / 9;
if (diKeys[DIK_PRIOR] & 0x80) { g_pag = (g_pag + 1) % pags; g_tick = GetTickCount(); }
if (diKeys[DIK_NEXT] & 0x80) { g_pag = (g_pag - 1 + pags) % pags; g_tick = GetTickCount(); }
if (diKeys[DIK_R] & 0x80) { g_rot = (g_rot + 1) % 4; g_tick = GetTickCount(); }
if (diKeys[DIK_EQUALS] & 0x80 && g_esc < 4) { g_esc++; g_tick = GetTickCount(); }
if (diKeys[DIK_MINUS] & 0x80 && g_esc > 1) { g_esc--; g_tick = GetTickCount(); }
}
}
void BuildingMod::OnGetMouseState(DIMOUSESTATE* diMouse) {
buildWindow->OnGetMouseState(diMouse);
if (buildMode && !InOtherGUI()) {
if (diMouse->rgbButtons[0] && ReadyToBreak()) {
BreakAction();
}
else if (diMouse->rgbButtons[1] && ReadyToPlace()) {
PlaceAction();
}
else if (diMouse->rgbButtons[2] && ReadyToPick()) {
PickAction();
}
diMouse->rgbButtons[0] = 0;
diMouse->rgbButtons[1] = 0;
diMouse->rgbButtons[2] = 0;
}
}
void BuildingMod::OnPresent(IDXGISwapChain* SwapChain, UINT SyncInterval, UINT Flags) {
buildWindow->Present();
}
int BuildingMod::OnWindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
return buildWindow->WindowProc(hwnd, uMsg, wParam, lParam);
}
void BuildingMod::OnZoneGenerated(cube::Zone* zone) {
if (zone->world != game->world) {
return;
}
buildNetwork->SendZoneLoad(game->client.host_steam_id, zone->position);
}
void BuildingMod::OnChunkRemesh(cube::Zone* zone) {
chunkUpdatesMtx.lock();
EnterCriticalSection(&game->world->zones_critical_section);
EnterCriticalSection(&game->world->zones_mesh_critical_section);
LongVector3* playerDotLocation = &game->GetPlayer()->entity_data.position;
LongVector3 playerBlockLocation(pydiv(playerDotLocation->x, cube::DOTS_PER_BLOCK),
pydiv(playerDotLocation->y, cube::DOTS_PER_BLOCK),
pydiv(playerDotLocation->z, cube::DOTS_PER_BLOCK));
bool playerAdjusted = false;
for (auto chunkUpdate = chunkUpdates.begin(); chunkUpdate != chunkUpdates.end(); ) {
if (pydiv(chunkUpdate->position.x, cube::BLOCKS_PER_ZONE) == zone->position.x && pydiv(chunkUpdate->position.y, cube::BLOCKS_PER_ZONE) == zone->position.y) {
if (!playerAdjusted &&
playerBlockLocation.x == chunkUpdate->position.x &&
playerBlockLocation.y == chunkUpdate->position.y &&
playerBlockLocation.z == chunkUpdate->position.z + 1) {
playerDotLocation->z += 1 * cube::DOTS_PER_BLOCK;
playerAdjusted = true;
}
game->world->SetBlock(chunkUpdate->position, chunkUpdate->block, true);
chunkUpdate = chunkUpdates.erase(chunkUpdate);
}
else {
chunkUpdate++;
}
}
LeaveCriticalSection(&game->world->zones_mesh_critical_section);
LeaveCriticalSection(&game->world->zones_critical_section);
chunkUpdatesMtx.unlock();
return;
}

static void LerSprites() {
    g_cubs.clear();
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA("sprites\\*.cub", &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            std::string caminho = std::string("sprites\\") + fd.cFileName;
            std::ifstream f(caminho, std::ios::binary | std::ios::ate);
            if (!f) continue;
            size_t tam = f.tellg();
            if (tam <= 12 || tam > 3000000) continue;
            f.seekg(0);
            std::vector<uint8_t> buf(tam);
            f.read((char*)buf.data(), tam);
            std::string sNome(fd.cFileName);
            std::wstring wNome(sNome.begin(), sNome.end());
            g_cubs.push_back({ wNome, buf });
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

