#pragma once
#include "playerbot/strategy/Value.h"

namespace ai
{
    class LastSpellCast 
    {
    public:
        LastSpellCast() : id(0), startedAtMs(0) {}

    public:
        void Set(uint32 id, ObjectGuid target, uint32 startedAtMs)
        {
            this->id = id;
            this->target = target;
            this->startedAtMs = startedAtMs;
        }
        
        void Reset()
        {
            id = 0;
            target.Set(0);
            startedAtMs = 0;
        }
    public:
        uint32 id;
        ObjectGuid target;
        uint32 startedAtMs;
    };
   
    class LastSpellCastValue : public ManualSetValue<LastSpellCast&>
	{
	public:
        LastSpellCastValue(PlayerbotAI* ai, std::string name = "last spell cast") : ManualSetValue<LastSpellCast&>(ai, data, name) {}

    private:
        LastSpellCast data;
    };
}
