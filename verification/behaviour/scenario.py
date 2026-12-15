"""Behaviour scenarios: a small semantic description of one gameplay situation, and its
translation into the scenario language of the two-engine oracle (verification/README.md).

A scenario names a level, a difficulty, where the hero stands, what he has, and the keys held
over time. It knows nothing of addresses or records: SETUP below is the only place that maps the
semantic names to the labels of the reference tracer, and the native replay
(tests/behaviour/replay_test.cpp) maps the same names to fields of GameState.
"""
from dataclasses import dataclass, field

# semantic name -> reference label. These are the only things a scenario can set up.
SETUP = {
    "lives": "Lives", "energy": "Energy", "energy_pieces": "EnergyPieces",
    "score_low": "ScoreLow", "score_high": "ScoreHigh", "extra_life_blocks": "ExtraLifeBlocks",
    "weapon": "PlayerWeaponType", "bonus_letters": "BonusLetterMask", "key_items": "SpecialItemMask",
    "flying": "PlayerAltModeFlag", "gliding": "PlayerAirFlags", "lights_off": "LightsOffFlag", "transform_timer": "EnemyTransformTimer",
    "level_end": "LevelEndMode", "end_signal": "EndSignal", "respawn": "RespawnState",
    "boss_energy": "BossEnergy", "level9_boss_energy": "Level9BossEnergy",
    "level5_hits_left": "Level5HitsLeft", "level5_phase": "Level5Phase", "slow_ticks": "SlowTickCount",
    "random_seed": "RandomSeed", "exit_level": "CurrentLevel",
    "checkpoint_x": "CheckpointX", "checkpoint_y": "CheckpointY",
}
WORDS = {"score_low", "score_high", "extra_life_blocks", "transform_timer", "boss_energy",
         "level9_boss_energy", "level5_phase", "slow_ticks", "random_seed", "checkpoint_x", "checkpoint_y"}
# The bonus rooms and second parts are entered as the game enters them, from the stage before
# (verification/scenarios/level0A.scn ...): a first segment whose first tick ends by warp or exit.
ENTRY = {10: (3, False, ["LevelEndMode=FF"]), 11: (2, False, ["LevelEndMode=FF"]), 12: (1, False, ["LevelEndMode=FF"]),
         13: (2, False, ["CurrentLevel=0C", "LevelEndMode=01"]), 14: (9, True, ["LevelEndMode=FF"]),
         15: (6, False, ["CurrentLevel=0E", "LevelEndMode=01"])}


@dataclass
class Scenario:
    id: str
    family: str
    purpose: str
    level: int
    ticks: int
    expert: bool = False
    spawn: tuple = None            # (x, y): the hero restarts there, as at a touched checkpoint
    setup: dict = field(default_factory=dict)      # semantic name -> value, on the first played tick
    events: list = field(default_factory=list)     # (tick, {semantic name: value}): later changes
    keys: list = field(default_factory=list)       # (first tick, last tick, "right fire"), ticks from 0
    segments: int = 1
    seed: int = None               # the generator's seed, when random

    @property
    def origin(self):
        """The reference tick that is the scenario's tick 0. The restart takes one tick."""
        return 1 if self.spawn else 0

    @property
    def segment(self):
        """The reference segment the scenario plays in."""
        return 1 if self.level in ENTRY else 0

    def to_scn(self):
        o, seg = self.origin, self.segment
        src, _, how = ENTRY.get(self.level, (self.level, None, []))
        expert = self.expert or src in (8, 9)
        out = ["# %s" % self.purpose, "name %s" % self.id,
               "start poke %d %s" % (src, "expert" if expert else "beginner"),
               "max-ticks %d" % (self.ticks + o + seg), "max-segments %d" % (self.segments + seg), "stop-at-frontend yes"]
        if how:
            out.append("poke 0 0 " + " ".join(how))
        if self.spawn:
            x, y = self.spawn
            out.append("poke %d 0 Lives=09 CheckpointX=%X CheckpointY=%X RespawnState=02" % (seg, x & 0xFFFF, y & 0xFFFF))
        for tick, values in [(0, {"lives": 9, **self.setup})] + list(self.events):
            if values.get("flying"):        # as the wings item does it (ProcessPlayerContacts, types 41h..4Ah)
                out.append("poke %d %d CurrentAnimId=FF" % (seg, tick + o))
            for k, v in values.items():
                w = 4 if k in WORDS else 2
                out.append("poke %d %d %s=%0*X" % (seg, tick + o, SETUP[k], w, v & (0xFFFF if w == 4 else 0xFF)))
        for a, b, keys in self.keys:
            if keys:
                out.append("hold %s %d-%d %s" % (seg if self.segments == 1 else "*", a + o, b + o, keys))
        return "\n".join(out) + "\n"
