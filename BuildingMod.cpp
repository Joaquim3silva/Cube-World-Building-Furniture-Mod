#include "BuildingMod.h"
#include "BuildNetwork/BuildNetwork.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <cmath>

namespace fs = std::filesystem;

#define BLOCK_BREAK_WAIT_TIME 150
#define BLOCK_PICK_WAIT_TIME 250
#define BLOCK_PLACE_WAIT_TIME 150

#define MOD_DIR "Mods\\BuildingMod\\"
#define CONFIG_DIR MOD_DIR "config\\"
#define BUILDTOGGLE_CONFIG CONFIG_DIR "buildToggle"

// --- SISTEMA DE MÓVEIS (.CUB) INTEGRADO ---
struct VoxelColor { uint8_t r, g, b; };
struct ModeloCub {
	std::wstring nome;
	uint32_t sizeX, sizeY, sizeZ;
	std::vector<VoxelColor> voxels;
};

struct BlocoSalvo {
	LongVector3 pos;
	cube::Block anterior;
};

struct MovelInstanciado {
	std::vector<BlocoSalvo> blocos;
};

static std::vector<ModeloCub> g_listaMoveis;
static std::vector<MovelInstanciado> g_moveisNoMundo;
static bool g_modoMoveis = false;
static int g_slotAtivo = 0;
static int g_paginaHotbar = 0;
static int g_rotacao = 0;
static int g_escala = 1;
static int g_filtroCor = 0;
static DWORD g_ultimoTickTecla = 0;

static void CarregarMoveisSprites(cube::Game* game) {
	g_listaMoveis.clear();
	std::string pasta = "sprites";
	if (!fs::exists(pasta)) {
		if (game) game->PrintMessage(L"[Furniture] Pasta 'sprites' nao encontrada.\n", 255, 80, 80);
		return;
	}

	for (const auto& entry : fs::directory_iterator(pasta)) {
		if (entry.path().extension() == ".cub") {
			std::ifstream arquivo(entry.path(), std::ios::binary);
			if (!arquivo.is_open()) continue;

			ModeloCub mod;
			mod.nome = entry.path().filename().wstring();
			arquivo.read(reinterpret_cast<char*>(&mod.sizeX), sizeof(uint32_t));
			arquivo.read(reinterpret_cast<char*>(&mod.sizeY), sizeof(uint32_t));
			arquivo.read(reinterpret_cast<char*>(&mod.sizeZ), sizeof(uint32_t));

			size_t total = static_cast<size_t>(mod.sizeX) * mod.sizeY * mod.sizeZ;
			if (total == 0 || total > 1000000) continue;

			mod.voxels.resize(total);
			arquivo.read(reinterpret_cast<char*>(mod.voxels.data()), total * sizeof(VoxelColor));
			g_listaMoveis.push_back(mod);
		}
	}
}

static VoxelColor AplicarFiltroCorMovel(VoxelColor cor) {
	if (g_filtroCor == 1) return { static_cast<uint8_t>(cor.r * 0.6), static_cast<uint8_t>(cor.g * 0.4), static_cast<uint8_t>(cor.b * 0.3) };
	if (g_filtroCor == 2) { uint8_t cinza = (cor.r + cor.g + cor.b) / 3; return { cinza, cinza, cinza }; }
	if (g_filtroCor == 3) return { 255, static_cast<uint8_t>(cor.g * 0.8 + 40), 30 };
	return cor;
}

static void MostrarMovelSelecionado(cube::Game* game) {
	if (!game || g_listaMoveis.empty()) return;
	int idx = (g_paginaHotbar * 9) + g_slotAtivo;
	if (idx >= static_cast<int>(g_listaMoveis.size())) idx = static_cast<int>(g_listaMoveis.size()) - 1;

	const wchar_t* nomesCores[] = { L"Original", L"Madeira", L"Pedra", L"Dourado" };
	wchar_t msg[256];
	swprintf(msg, L"[Slot %d | Pag %d] %s | Rot: %d | Escala: %dx | Cor: %s\n",
		g_slotAtivo + 1, g_paginaHotbar + 1, g_listaMoveis[idx].nome.c_str(), g_rotacao * 90, g_escala, nomesCores[g_filtroCor]);
	game->PrintMessage(msg, 255, 230, 120);
}

static void AbrirListaSpritesNoChat(cube::Game* game) {
	if (!game) return;
	CarregarMoveisSprites(game);
	if (g_listaMoveis.empty()) {
		game->PrintMessage(L"[Furniture] Nenhum arquivo .cub encontrado na pasta 'sprites'.\n", 255, 80, 80);
		return;
	}

	int totalPaginas = (static_cast<int>(g_listaMoveis.size()) + 8) / 9;
	if (g_paginaHotbar >= totalPaginas) g_paginaHotbar = 0;

	wchar_t cabecalho[256];
	swprintf(cabecalho, L"=== MOVEIS NA PASTA SPRITES (Pagina %d/%d - Total: %zu) ===\n",
		g_paginaHotbar + 1, totalPaginas, g_listaMoveis.size());
	game->PrintMessage(cabecalho, 135, 206, 250);

	int inicio = g_paginaHotbar * 9;
	for (int i = 0; i < 9; ++i) {
		int idx = inicio + i;
		if (idx >= static_cast<int>(g_listaMoveis.size())) break;

		wchar_t linha[256];
		swprintf(linha, L"  [Tecla %d] %s\n", i + 1, g_listaMoveis[idx].nome.c_str());
		if (i == g_slotAtivo) {
			game->PrintMessage(linha, 70, 255, 70);
		}
		else {
			game->PrintMessage(linha, 220, 220, 220);
		}
	}
	game->PrintMessage(L"Use 1-9 para escolher | PageUp/PageDown para mudar pagina.\n", 180, 180, 180);
}
// ------------------------------------------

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
		if (g_modoMoveis && !g_moveisNoMundo.empty()) {
			for (int i = static_cast<int>(g_moveisNoMundo.size()) - 1; i >= 0; --i) {
				bool acertouMovel = false;
				for (const auto& b : g_moveisNoMundo[i].blocos) {
					if (std::abs(b.pos.x - hitLocation.x) <= 2 &&
						std::abs(b.pos.y - hitLocation.y) <= 2 &&
						std::abs(b.pos.z - hitLocation.z) <= 2) {
						acertouMovel = true;
						break;
					}
				}
				if (acertouMovel) {
					std::vector<std::pair<cube::Block, LongVector3>> restaurar;
					for (const auto& b : g_moveisNoMundo[i].blocos) {
						restaurar.push_back({ b.anterior, b.pos });
					}
					QueueBlocks(restaurar);
					g_moveisNoMundo.erase(g_moveisNoMundo.begin() + i);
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
		if (g_modoMoveis && !g_listaMoveis.empty()) {
			int idx = (g_paginaHotbar * 9) + g_slotAtivo;
			if (idx >= static_cast<int>(g_listaMoveis.size())) idx = static_cast<int>(g_listaMoveis.size()) - 1;
			const ModeloCub& modelo = g_listaMoveis[idx];

			std::vector<std::pair<cube::Block, LongVector3>> blocosParaColocar;
			MovelInstanciado novoMovel;

			int offsetX = static_cast<int>(modelo.sizeX) / 2;
			int offsetY = static_cast<int>(modelo.sizeY) / 2;

			for (uint32_t z = 0; z < modelo.sizeZ; ++z) {
				for (uint32_t y = 0; y < modelo.sizeY; ++y) {
					for (uint32_t x = 0; x < modelo.sizeX; ++x) {
						VoxelColor cor = modelo.voxels[x + y * modelo.sizeX + z * modelo.sizeX * modelo.sizeY];
						if (cor.r == 0 && cor.g == 0 && cor.b == 0) continue;

						cor = AplicarFiltroCorMovel(cor);
						int lx = static_cast<int>(x) - offsetX;
						int ly = static_cast<int>(y) - offsetY;
						int rx = lx, ry = ly;

						if (g_rotacao == 1) { rx = -ly; ry = lx; }
						else if (g_rotacao == 2) { rx = -lx; ry = -ly; }
						else if (g_rotacao == 3) { rx = ly; ry = -lx; }

						for (int sz = 0; sz < g_escala; ++sz) {
							for (int sy = 0; sy < g_escala; ++sy) {
								for (int sx = 0; sx < g_escala; ++sx) {
									LongVector3 posFinal(
										hitLocation.x + (rx * g_escala) + sx,
										hitLocation.y + (ry * g_escala) + sy,
										hitLocation.z + (static_cast<int>(z) * g_escala) + sz
									);

									cube::Block anterior = game->world->GetBlockInterpolated(posFinal);
									novoMovel.blocos.push_back({ posFinal, anterior });

									cube::Block block;
									block.red = cor.r;
									block.green = cor.g;
									block.blue = cor.b;
									block.type = cube::Block::Type::Solid;
									block.breakable = 1;
									blocosParaColocar.push_back({ block, posFinal });
								}
							}
						}
					}
				}
			}

if (!blocosParaColocar.empty()) {
QueueBlocks(blocosParaColocar);
g_moveisNoMundo.push_back(novoMovel);
LongVector3 soundPos = hitLocation * cube::DOTS_PER_BLOCK;
game->PlaySoundEffect(cube::Game::sound_arrow_destroy, soundPos, 0.25f, 1.0f);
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
CarregarMoveisSprites(nullptr);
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
if (InOtherGUI()) return;
DWORD agora = GetTickCount();
// Tecla B: Alterna (liga/desliga) o Modo Moveis
if ((diKeys[DIK_B] & 0x80) && (agora - g_ultimoTickTecla > 250)) {
g_ultimoTickTecla = agora;
g_modoMoveis = !g_modoMoveis;
if (g_modoMoveis) {
if (!buildMode) ToggleBuildMode();
CarregarMoveisSprites(game);
if (game) game->PrintMessage(L"[Furniture] Modo Moveis ATIVADO! Aperte V para ver todos da pasta sprites.\n", 70, 255, 70);
MostrarMovelSelecionado(game);
}
else {
if (game) game->PrintMessage(L"[Furniture] Modo Moveis DESATIVADO (voltou para blocos simples).\n", 255, 70, 70);
}
return;
}
// Tecla V: Abre a lista completa de todos os moveis .cub da pasta sprites
if ((diKeys[DIK_V] & 0x80) && (agora - g_ultimoTickTecla > 250)) {
g_ultimoTickTecla = agora;
if (!buildMode) ToggleBuildMode();
g_modoMoveis = true;
AbrirListaSpritesNoChat(game);
return;
}
// Controles da Hotbar (1-9), Paginas e Customizacao (R, C, +, -)
if (buildMode && g_modoMoveis && !g_listaMoveis.empty()) {
if (agora - g_ultimoTickTecla > 180) {
bool mudou = false;
for (int i = 0; i < 9; ++i) {
if (diKeys[0x02 + i] & 0x80) {
g_slotAtivo = i;
mudou = true;
}
}
int totalPaginas = (static_cast(g_listaMoveis.size()) + 8) / 9;
if (diKeys[DIK_PRIOR] & 0x80) {
g_paginaHotbar = (g_paginaHotbar + 1) % totalPaginas;
g_ultimoTickTecla = agora;
AbrirListaSpritesNoChat(game);
return;
}
if (diKeys[DIK_NEXT] & 0x80) {
g_paginaHotbar = (g_paginaHotbar - 1 + totalPaginas) % totalPaginas;
g_ultimoTickTecla = agora;
AbrirListaSpritesNoChat(game);
return;
}
if (diKeys[DIK_R] & 0x80) { g_rotacao = (g_rotacao + 1) % 4; mudou = true; }
if (diKeys[DIK_C] & 0x80) { g_filtroCor = (g_filtroCor + 1) % 4; mudou = true; }
if (diKeys[DIK_EQUALS] & 0x80) { if (g_escala < 4) g_escala++; mudou = true; }
if (diKeys[DIK_MINUS] & 0x80) { if (g_escala > 1) g_escala--; mudou = true; }
if (mudou) {
g_ultimoTickTecla = agora;
MostrarMovelSelecionado(game);
}
}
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
