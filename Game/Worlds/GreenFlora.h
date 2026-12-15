#pragma once

#include "GreenFloraRuntime.h"
#include "../Player.h"

// Spielbare GreenFlora-Welt: Einstiegspunkt für Setup, Update und Rendern.
class GreenFlora : public GreenFloraRuntime {
public:
    explicit GreenFlora(Window& window);

    void setUpWorld() override;
    void onUpdate(float deltaTime) override;
    void onRender(double deltaTime) override;

private:
    Player player_;
};
