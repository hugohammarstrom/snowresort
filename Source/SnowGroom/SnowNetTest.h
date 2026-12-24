#pragma once
class ASnowGameState;
/** Two real games over a real connection, driven by a script: -NetTest=host and -NetTest=guest. See Tools/nettest.sh. */
void RunNetTest(ASnowGameState& State, float Dt);
