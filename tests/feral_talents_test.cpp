#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using uint32 = unsigned;
using uint8 = unsigned char;
constexpr int CLASS_DRUID = 11, MAX_TALENT_RANK = 5, CONFIG_FLOAT_RATE_TALENT = 0;
int irand(int lo, int) { return lo; }
struct World { float getConfig(int) { return 1; } } sWorld;
struct SpellEntry { const char* SpellName[1] = {"test"}; };
struct Facade { SpellEntry entry; SpellEntry* LookupSpellInfo(uint32) { return &entry; } } sServerFacade;

struct TalentEntry
{
    int TalentID, TalentTab, Row, Col, DependsOn, DependsOnRank;
    uint32 RankID[5]{};
};
struct TalentTabEntry { int TalentTabID, tabpage, ClassMask = 1024; };
struct TalentTabs
{
    TalentTabEntry tabs[3] = {{0,0}, {1,1}, {2,2}};
    TalentTabEntry* LookupEntry(int i) { return &tabs[i]; }
} sTalentTabStore;
struct TalentStore
{
    std::map<int, TalentEntry> rows;
    size_t GetNumRows() { return rows.rbegin()->first + 1; }
    TalentEntry* LookupEntry(int i) { return rows.count(i) ? &rows.at(i) : nullptr; }
} sTalentStore;
struct Player
{
    uint32 level = 10;
    bool real = false;
    std::set<uint32> spells;
    uint32 GetGUIDLow() { return 1; }
    uint32 GetLevel() { return level; }
    uint32 CalculateTalentsPoints() { return level >= 10 ? level - 9 : 0; }
    uint8 getClass() { return CLASS_DRUID; }
    uint32 getClassMask() { return 1024; }
    bool HasSpell(uint32 id) { return spells.count(id); }
    void removeSpell(uint32 id, bool, bool) { spells.erase(id); }
    void learnSpell(uint32 id, bool) { spells.insert(id); }
    Player* GetSession() { return this; }
    std::string GetRemoteAddress() { return real ? "player" : "disconnected/bot"; }
    Player* GetPlayerbotAI() { return this; }
    void UpdateTalentSpec() {}
};
#include "talent_types.inc"
#include "talent_apply.inc"
void TalentSpec::SetPublicNote(Player*) {}
#include "talent_parse.inc"
#include "talent_plan.inc"

struct Config
{
    ClassSpecs classSpecs[12];
    std::vector<TalentSpec> feralLevelingTalents;
    std::string autoPickTalents = "full";
} sPlayerbotAIConfig;
struct Saved
{
    uint32 number = 0;
    std::string link;
    uint32 GetValue(uint32, std::string) { return number; }
    std::string GetData(uint32, std::string) { return link; }
    void SetValue(uint32, std::string key, uint32 value, std::string data = {})
    {
        if (key == "specNo") number = value;
        else link = data;
    }
    bool IsRandomBot(Player*) { return true; }
} sRandomPlayerbotMgr;
enum class BotRoles { BOT_ROLE_NONE };
struct AiFactory { static BotRoles GetPlayerRoles(uint8, int) { return BotRoles::BOT_ROLE_NONE; } };
struct ChatHelper { static std::string formatClass(Player*, int) { return "druid"; } };
struct ChangeTalentsAction
{
    static bool ApplyFeralTalents(Player*, uint32, std::ostringstream&);
    static bool AutoSelectTalents(Player*, std::ostringstream*, BotRoles role = BotRoles::BOT_ROLE_NONE);
    static std::vector<TalentPath*> getPremadePaths(uint8, std::string, BotRoles role = BotRoles::BOT_ROLE_NONE);
    static std::vector<TalentPath*> getPremadePaths(Player*, TalentSpec*);
    static TalentPath* getPremadePath(uint8, int);
    static void listPremadePaths(uint8, std::vector<TalentPath*>, std::ostringstream*);
    static TalentPath* PickPremadePath(std::vector<TalentPath*>, bool);
    static TalentSpec* GetBestPremadeSpec(Player*, int);
};
#include "talent_select.inc"

static void Check(bool ok, std::string message)
{
    if (!ok) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
}

int main(int argc, char** argv)
{
    Check(argc == 2, "expected config path");
    // Classic druid layout in calculator order. Only first rank IDs need
    // to match the live spells. Higher ranks have distinct synthetic IDs.
    struct Row { int id, page, row, col, first, ranks, dependency = 0, required = 0; };
    Row layout[] = {
        {762,0,0,0,16814,5}, {761,0,0,1,16689,1}, {921,0,0,2,17245,4,761,0},
        {787,0,1,0,16918,3}, {763,0,1,1,16821,5}, {791,0,1,2,16902,5},
        {781,0,1,3,16833,3}, {782,0,2,0,16836,3}, {788,0,2,2,16864,1,791,4},
        {764,0,2,3,16819,2}, {792,0,3,1,16909,5,763,4}, {784,0,3,2,16850,5},
        {789,0,4,1,16880,1}, {783,0,4,2,16845,3}, {790,0,5,1,16896,5,789,0},
        {793,0,6,1,24858,1}, {796,1,0,1,16934,5}, {795,1,0,2,16858,5},
        {799,1,1,0,16947,5}, {797,1,1,1,16940,2}, {794,1,1,2,16929,5},
        {807,1,2,0,17002,2}, {804,1,2,1,16979,1}, {798,1,2,2,16942,3},
        {802,1,3,0,16966,2}, {803,1,3,1,16972,3}, {800,1,3,2,16952,2,798,2},
        {801,1,3,3,16958,2,798,2}, {805,1,4,0,16998,2}, {1162,1,4,2,16857,1},
        {808,1,5,1,17003,5,803,2}, {809,1,6,1,17007,1}, {821,2,0,1,17050,5},
        {822,2,0,2,17056,5}, {824,2,1,0,17069,5}, {823,2,1,1,17063,5},
        {826,2,1,2,17079,2}, {829,2,2,1,17106,3}, {827,2,2,2,5570,1},
        {841,2,2,3,17118,5}, {843,2,3,1,24968,5}, {830,2,3,3,17111,3},
        {831,2,4,0,17116,1,824,4}, {828,2,4,2,17104,5,827,0}, {842,2,4,3,17123,2},
        {825,2,5,2,17074,5}, {844,2,6,1,18562,1,843,4},
    };
    for (auto r : layout)
    {
        auto& t = sTalentStore.rows[r.id];
        t = {r.id, r.page, r.row, r.col, r.dependency, r.required};
        t.RankID[0] = r.first;
        for (int rank = 1; rank < r.ranks; ++rank)
            t.RankID[rank] = 100000 + r.id * 10 + rank;
    }
    auto& druid = sPlayerbotAIConfig.classSpecs[CLASS_DRUID];
    druid = ClassSpecs(1024);
    std::ifstream file(argv[1]);
    std::map<std::string, std::string> config;
    for (std::string line; std::getline(file, line); )
    {
        std::istringstream in(line);
        std::string key, eq, value;
        if (in >> key >> eq >> value && eq == "=") config[key] = value;
    }
    std::ostringstream out;
    auto& plan = sPlayerbotAIConfig.feralLevelingTalents;
    auto const link = config["AiPlayerbot.FeralLevelingSpec"];
    plan = ai::druid::BuildFeralLevelingTalents(druid.baseSpec, link, out);
    Check(plan.size() == 52 && plan.back().GetTalentLink() == "014005301-5050021323022151-05", out.str() + " invalid plan");
    Check(ai::druid::BuildFeralLevelingTalents(druid.baseSpec, "1-2-3", out).empty(), "short build");
    Check(ai::druid::BuildFeralLevelingTalents(druid.baseSpec, "1---2", out).empty(), "invalid link");
    for (int id : {0, 1, 2, 7, 8})
    {
        druid.talentPath.emplace_back(id, "test", 100);
        auto& target = druid.talentPath.back().talentSpec;
        target.emplace_back(&druid.baseSpec, config.at("AiPlayerbot.PremadeSpecLink.11." + std::to_string(id) + ".60"));
    }

    for (int id : {0, 1, 7})
    {
        Player bot;
        auto& saved = sRandomPlayerbotMgr;
        saved.number = id ? id + 1 : 0; // Also exercise first-time automatic selection.
        for (bot.level = 10; bot.level <= 60; ++bot.level)
        {
            ChangeTalentsAction::AutoSelectTalents(&bot, &out);
            TalentSpec actual(&bot);
            Check(saved.number == id + 1, "lost original preset");
            Check(actual.GetTalentPoints(0) + actual.GetTalentPoints(1) + actual.GetTalentPoints(2) == bot.level - 9,
                "wrong budget at " + std::to_string(bot.level));
            if (bot.level < 60)
            {
                Check(actual.GetTalentLink() == plan[bot.level - 9].GetTalentLink(), "wrong leveling allocation");
                Check(bot.HasSpell(16857) == (bot.level >= 30), "feral fire");
                Check(bot.HasSpell(17007) == (bot.level >= 40), "leader of the pack");
                Check(bot.HasSpell(16864) == (bot.level >= 54), "omen of clarity");
                if (bot.level == 59)
                    Check(actual.GetTalentLink() == "014005301-5050021313022151-05", "last point deferred");
            }
            else
            {
                auto const expected = config.at("AiPlayerbot.PremadeSpecLink.11." + std::to_string(id) + ".60");
                Check(actual.GetTalentLink() == expected, "wrong final spec");
                ChangeTalentsAction::AutoSelectTalents(&bot, &out);
                Check(TalentSpec(&bot).GetTalentLink() == expected, "rerolled at cap");
            }
        }
    }
    Player bot;
    bot.level = 35;
    for (auto number : {0u, 3u, 9u, 99u})
        Check(!ChangeTalentsAction::ApplyFeralTalents(&bot, number, out), "invalid or non-feral path");
    bot.real = true;
    Check(!ChangeTalentsAction::ApplyFeralTalents(&bot, 1, out), "real player");
    bot.real = false;
    sRandomPlayerbotMgr.number = 0;
    sRandomPlayerbotMgr.link = config.at("AiPlayerbot.PremadeSpecLink.11.0.60");
    ChangeTalentsAction::AutoSelectTalents(&bot, &out);
    Check(!sRandomPlayerbotMgr.number && !sRandomPlayerbotMgr.link.empty(), "manual link");
    Check(ChangeTalentsAction::ApplyFeralTalents(&bot, 2, out) &&
        TalentSpec(&bot).GetTalentLink() == plan[26].GetTalentLink(), "reconcile on login");
    plan.clear();
    Check(!ChangeTalentsAction::ApplyFeralTalents(&bot, 1, out), "disabled config");
}
