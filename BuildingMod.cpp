static int g_teclaAtalhoMoveis = DIK_B; // Atalho padrao: tecla B
static bool g_aguardandoNovaTecla = false;

void BuildingMod::OnGetKeyboardState(BYTE* diKeys) {
	buildWindow->OnGetKeyboardState(diKeys);
	buildButton.Update(diKeys);
	if (buildButton.Pressed()) {
		ToggleBuildMode();
	}

	if (InOtherGUI()) return;

	DWORD agora = GetTickCount();

	// Se o jogador digitou /atalho, captura a proxima tecla apertada
	if (g_aguardandoNovaTecla && (agora - g_ultimoTickTecla > 300)) {
		for (int k = 1; k < 256; ++k) {
			if (diKeys[k] & 0x80) {
				g_teclaAtalhoMoveis = k;
				g_aguardandoNovaTecla = false;
				g_ultimoTickTecla = agora;
				if (game) game->PrintMessage(L"[Furniture] Novo atalho salvo com sucesso!\n", 70, 255, 70);
				return;
			}
		}
	}

	// Aperta B (ou o atalho escolhido) para ativar e selecionar o proximo movel
	if ((diKeys[g_teclaAtalhoMoveis] & 0x80) && (agora - g_ultimoTickTecla > 220)) {
		g_ultimoTickTecla = agora;
		if (!buildMode) ToggleBuildMode();

		if (!g_modoMoveis) {
			g_modoMoveis = true;
			CarregarMoveisSprites(game);
		}
		else if (!g_listaMoveis.empty()) {
			g_slotAtivo = (g_slotAtivo + 1) % 9;
			if (g_slotAtivo == 0) {
				int totalPaginas = (static_cast<int>(g_listaMoveis.size()) + 8) / 9;
				g_paginaHotbar = (g_paginaHotbar + 1) % totalPaginas;
			}
		}
		MostrarMovelSelecionado(game);
	}

	if (buildMode && g_modoMoveis && !g_listaMoveis.empty()) {
		if (agora - g_ultimoTickTecla > 180) {
			bool mudou = false;

			// Teclas 1 a 9 selecionam direto o slot da hotbar
			for (int i = 0; i < 9; ++i) {
				if (diKeys[0x02 + i] & 0x80) {
					g_slotAtivo = i;
					mudou = true;
				}
			}

			int totalPaginas = (static_cast<int>(g_listaMoveis.size()) + 8) / 9;
			if (diKeys[DIK_PRIOR] & 0x80) { g_paginaHotbar = (g_paginaHotbar + 1) % totalPaginas; mudou = true; }
			if (diKeys[DIK_NEXT] & 0x80) { g_paginaHotbar = (g_paginaHotbar - 1 + totalPaginas) % totalPaginas; mudou = true; }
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
