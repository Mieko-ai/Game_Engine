//
// Created by Konstantin on 12.12.2026.
//

#ifndef GAME_ENGINE_GREENFLORABIOM_H
#define GAME_ENGINE_GREENFLORABIOM_H

#include "GreenFloraTerrain.h"
#include "world/Block_Data.h"

// Entscheidet, aus welchem Block das GreenFlora-Terrain an einer Stelle besteht.
class GreenFloraBiom {
public:
    // Alle Blöcke, die das Biom verwenden darf (geladen in GreenFlora::setUpWorld).
    struct Blocks {
        BlockId stone, stone2, dirt, dirt2, grass, grass2, snow, snow2;
    };

    // Block an der Weltposition. Wird auch für Luft (sample.density <= 0) aufgerufen:
    // das grobe Dichte-Gitter übernimmt den Block knapp über der Oberfläche, deshalb
    // immer einen echten Block liefern. Läuft parallel auf den Worker-Threads: nur
    // lesen, kein veränderlicher Zustand.
    static BlockId getBlock(const Blocks& blocks, const greenFlora::Sample& sample,
                            int wx, int wy, int wz);

private:
    // Wert der Noise-Textur an der Weltposition, 0 = dunkelste, 1 = hellste Stelle.
    // 1 Pixel = 1 Block, die Textur wiederholt sich.
    static float sampleNoiseTexture(int wx, int wz);

    // So viele Blöcke unter der Oberfläche gehören noch zur Schicht.
    static constexpr int surfaceDepth = 3;

    // Ab dieser Höhe beginnt die Schicht (...Noise = gemischter Übergang darunter).
    static constexpr int snowlayer  = 210;
    static constexpr int snowNoise  = 200;
    static constexpr int stoneLayer = 188;
    static constexpr int stoneNoise = 182;
    static constexpr int grassLayer = 162;
    static constexpr int grassNoise = 156;
    static constexpr int dirtLayer  = 50;

};


#endif //GAME_ENGINE_GREENFLORABIOM_H
