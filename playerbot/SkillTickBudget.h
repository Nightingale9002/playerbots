#pragma once

namespace ai
{
    // One accepted AI skill decision per update. Failed candidates leave the
    // slot open; the next update begins with fresh state. This is not a GCD,
    // a retry cooldown, or a gate on emergency movement/native spell effects.
    class SkillTickBudget
    {
    public:
        void BeginTick() { issued = false; }
        bool Issued() const { return issued; }
        void NoteSuccess() { issued = true; }
    private:
        bool issued = false;
    };
}
