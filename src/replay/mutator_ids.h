#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
namespace sc2 {
inline std::string MutatorFromUpgrade(const std::string& upgrade) {
    static const std::unordered_map<std::string, std::string> ids = {
        {"AfraidOfTheDark", "Afraid of the Dark"},
        {"AllEnemiesCloaked", "We Move Unseen"},
        {"Avenger", "Avenger"},
        {"Barrier", "Barrier"},
        {"BlackFog", "Darkness"},
        {"BlizzConChallenge", "BlizzCon Challenge"},
        {"Blizzard", "Blizzard"},
        {"Bloodlust", "Bloodlust"},
        {"BoomBots", "Boom Bots"},
        {"ConcussiveAttacks", "Concussive Attacks"},
        {"CycleRandom", "Chaos Studios"},
        {"DamageBounce", "Diffusion"},
        {"DamageReflect", "Double-Edged"},
        {"DarkMirror", "Dark Mirror"},
        {"DeathAOE", "Self Destruction"},
        {"DeathPull", "Fatal Attraction"},
        {"DropPods", "Aggressive Deployment"},
        {"Endurance", "Endurance"},
        {"Entomb", "Mineral Shields"},
        {"Evolve", "Transmutation"},
        {"Fear", "Fear"},
        {"FireFight", "Scorched Earth"},
        {"Fireworks", "Fireworks"},
        {"FoodHunt", "Turkey Shoot"},
        {"GiftFight", "Gift Exchange"},
        {"GreatWall", "Great Wall"},
        {"HardenedWill", "Hardened Will"},
        {"HeroesFromTheStorm", "Heroes from the Storm"},
        {"HeroesfromtheStormOld", "Heroes from the Storm"},
        {"HybridNuke", "Mutually Assured Destruction"},
        {"ICollectIChange", "I Collect, I Change"},
        {"InfestationStation", "Infestation Station"},
        {"InfestedTerranSpawner", "Outbreak"},
        {"Inspiration", "Inspiration"},
        {"Insubordination", "Insubordination"},
        {"JustDie", "Just Die!"},
        {"KillBots", "Kill Bots"},
        {"KillKarma", "Naughty List"},
        {"LaserDrill", "Laser Drill"},
        {"LavaBurst", "Lava Burst"},
        {"LazyWorkers", "Nap Time"},
        {"LevelPlayingField", "Level Playing Field"},
        {"LifeLeech", "Life Leech"},
        {"LongRange", "Long Range"},
        {"Magnificent", "Mag-nificent"},
        {"Matryoshka", "Matryoshka"},
        {"MissileBarrage", "Missile Command"},
        {"MomentOfSilence", "Moment of Silence"},
        {"Mothership", "Mothership"},
        {"Necronomicon", "Necronomicon"},
        {"NoResources", "Slim Pickings"},
        {"NuclearMines", "Nuclear Mines"},
        {"Nukes", "Going Nuclear"},
        {"OldTimes", "Old Times"},
        {"OopsAllCasters", "Power Overwhelming"},
        {"OrbitalStrike", "Orbital Strike"},
        {"OrderCosts", "Micro Transactions"},
        {"PhotonOverload", "Photon Overload"},
        {"Plague", "Black Death"},
        {"Polarity", "Polarity"},
        {"Propagate", "Propagators"},
        {"PurifierBeam", "Purifier Beam"},
        {"Random", "Random"},
        {"Reanimators", "Void Reanimators"},
        {"RedEnvelopes", "Lucky Envelopes"},
        {"ReducedVision", "Shortsighted"},
        {"RepulsiveField", "Repulsive Field"},
        {"RipFieldGenerators", "Rip Field Generators"},
        {"Shapeshifters", "Shapeshifters"},
        {"SharedSupply", "Sharing Is Caring"},
        {"SideStep", "Evasive Maneuvers"},
        {"Sluggish", "Sluggishness"},
        {"SpawnBroodlings", "Alien Incubation"},
        {"SpiderMines", "Minesweeper"},
        {"StoneZealots", "Stone Zealots"},
        {"StructureSteal", "Eminent Domain"},
        {"SupremeCommander", "Supreme Commander"},
        {"TemporalField", "Temporal Field"},
        {"TheMist", "The Mist"},
        {"TheUsualSuspects", "The Usual Suspects"},
        {"TimeWarp", "Time Warp"},
        {"Tornadoes", "Twister"},
        {"TrickOrTreat", "Trick or Treat"},
        {"UberDarkness", "Afraid of the Dark"},
        {"UndyingEvil", "Undying Evil"},
        {"UnitSpeed", "Speed Freaks"},
        {"Vertigo", "Vertigo"},
        {"VoidRifts", "Void Rifts"},
        {"WalkingInfested", "Walking Infested"},
    };
    constexpr const char* prefix = "mutatorinfo";
    if (upgrade.rfind(prefix, 0) != 0) return {};
    auto i = ids.find(upgrade.substr(12));
    return i == ids.end() ? std::string{} : i->second;
}

// Exact tracker signatures cross-checked against labeled mutations and normal Brutal replays.
inline const std::unordered_map<std::string_view, std::string_view> kBrutalPlusUnitMarkers = {
    {"MutatorStormCloud", "Blizzard"},
    {"MutatorBoomBot", "Boom Bots"},
    {"MutatorAmonArtanis", "Heroes from the Storm"}, {"MutatorAmonDehaka", "Heroes from the Storm"},
    {"MutatorAmonKerrigan", "Heroes from the Storm"}, {"MutatorAmonNova", "Heroes from the Storm"},
    {"MutatorAmonRaynor", "Heroes from the Storm"}, {"MutatorAmonZagara", "Heroes from the Storm"},
    {"MutatorKillBot", "Kill Bots"}, {"MutatorDeathBot", "Kill Bots"}, {"MutatorMurderBot", "Kill Bots"},
    {"MutatorLaserDrill", "Laser Drill"}, {"DamagedMutatorLaserDrill", "Laser Drill"},
    {"MutatorCloakedMine", "Mag-nificent"},
    {"MutatorSpiderMine", "Minesweeper"}, {"MutatorSpiderMineBurrowed", "Minesweeper"},
    {"MutatorMissileStandard", "Missile Command"}, {"MutatorMissileSplitter", "Missile Command"},
    {"MutatorMissileNuke", "Missile Command"},
    {"MutatorPropagator", "Propagators"},
    {"MutatorPurifierBeam", "Purifier Beam"},
    {"MutatorMineralCrystal", "Slim Pickings"},
    {"MutatorTornado", "Twister"},
    {"MutatorVoidReanimator", "Void Reanimators"},
    {"MutatorVoidRift", "Void Rifts"},
};

inline const std::unordered_map<std::string_view, std::string_view> kBrutalPlusUpgradeMarkers = {
    {"MutatorJustDie", "Just Die!"},
    {"MutatorLongRange", "Long Range"},
    {"MutatorShortSighted", "Shortsighted"},
};

class BrutalPlusMutatorDetector {
public:
    void Unit(std::string_view type) {
        if (const auto it = kBrutalPlusUnitMarkers.find(type); it != kBrutalPlusUnitMarkers.end()) Add(it->second);
    }

    void Upgrade(std::string_view type) {
        if (const auto it = kBrutalPlusUpgradeMarkers.find(type); it != kBrutalPlusUpgradeMarkers.end()) {
            Add(it->second);
        } else if (type == "MutatorIsPlayer1" || type == "MutatorIsPlayer2") {
            if (type == "MutatorIsPlayer1") saw_player_one_ = true;
            else saw_player_two_ = true;
            if (saw_player_one_ && saw_player_two_) Add("Polarity");
        }
    }

    std::vector<std::string> Finish() {
        std::sort(mutators_.begin(), mutators_.end());
        return std::move(mutators_);
    }

private:
    void Add(std::string_view name) {
        if (std::find(mutators_.begin(), mutators_.end(), name) == mutators_.end()) mutators_.emplace_back(name);
    }

    bool saw_player_one_ = false;
    bool saw_player_two_ = false;
    std::vector<std::string> mutators_;
};
}
