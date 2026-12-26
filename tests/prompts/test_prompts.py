"""Render tests for the SNSextras prompts and triggers, with Inja and mocked SkyrimNet, OStimNet, DeD, FMR and MARAS
functions (see README.md here). Usage: python3 -I tests/prompts/test_prompts.py PATH/TO/render"""
import json, os, subprocess, sys, tempfile, yaml

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
H = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "render")
EXT = os.path.join(ROOT, "dist", "SKSE", "Plugins", "SkyrimNet", "external")
tmp = tempfile.mkdtemp()

# ======================= OmniSight OStim and DeD cum comments (community.snsextras)
L = os.path.join(EXT, "community.snsextras")
PATCH = L
PORT = L + '/prompts/submodules/omnisight_scene/0105_ostim_scene.prompt'
B175 = PATCH + '/prompts/submodules/character_bio/0175_ded_cum.prompt'
U520 = PATCH + '/prompts/submodules/user_final_instructions/0520_ded_cum_disposition.prompt'
TRIG = PATCH + '/triggers/sdb_cum_ambient_narr.yaml'

trig_doc = yaml.safe_load(open(TRIG))
assert trig_doc['name'] == 'sdb_cum_ambient_narr' and trig_doc['eventCriteria']['eventType'] == 'sdb_cum_ambient_narr'
TRIG_T = os.path.join(tmp, 'trigger_content.prompt')
open(TRIG_T, 'w').write(trig_doc['response']['content'])

PLAYER = {'name': 'Dragonborn', 'UUID': 20}
BASE_ACTORS = {'101': {'name': 'Mjoll'}, '102': {'name': 'Lydia'}, '103': {'name': 'Aela'}}
ALL = ['DeD_Cum.esp', 'TT_OStimNet.esp']

def world(**kw):
    w = {'plugins': ALL, 'player': dict(PLAYER), 'actors': json.loads(json.dumps(BASE_ACTORS)), 'nearby': [101, 102, 103], 'los': []}
    for k, v in kw.items():
        if k == 'player_extra': w['player'].update(v)
        elif k == 'actor_extra':
            for u, d in v.items(): w['actors'][u].update(d)
        else: w[k] = v
    return w

def render(tpl, w, trim):
    p = os.path.join(tmp, 'w.json'); json.dump(w, open(p, 'w'))
    try:
        r = subprocess.run([H, tpl, p] + (['trim'] if trim else []), capture_output=True, text=True, timeout=10)
    except subprocess.TimeoutExpired:
        return 9, 'HANG ' + json.dumps(w)
    return r.returncode, r.stdout

passed = failed = 0
def check(name, tpl, w, want=(), absent=(), empty=False):
    global passed, failed
    for trim in (False, True):
        rc, out = render(tpl, w, trim)
        ok = rc == 0 and all(s in out for s in want) and not any(s in out for s in absent)
        if empty: ok = ok and out.strip() == ''
        if ok: passed += 1
        else:
            failed += 1
            print(f'FAIL {name} (trim={trim}) rc={rc}\n---\n{out}\n---')

# ---------------- trigger content ----------------
T_LOS = [[101, 102]]
check('trig: Mjoll sees marked Lydia', TRIG_T, world(actor_extra={'102': {'marks': ['face']}}, los=T_LOS),
      want=['Mjoll can see the cum on Lydia. They feel the need'], absent=['Aela'])
check('trig: witness in scene -> empty', TRIG_T, world(actor_extra={'102': {'marks': ['face']}, '101': {'scene': True}}, los=T_LOS), empty=True)
check('trig: wearer in scene -> empty', TRIG_T, world(actor_extra={'102': {'marks': ['face'], 'scene': True}}, los=T_LOS), empty=True)
check('trig: no sight -> empty', TRIG_T, world(actor_extra={'102': {'marks': ['face']}}, los=[[103, 101]]), empty=True)
check('trig: nobody marked -> empty', TRIG_T, world(los=T_LOS), empty=True)
check('trig: player marked, two see', TRIG_T, world(player_extra={'marks': ['thighs']}, los=[[101, 20], [103, 20]]),
      want=['Mjoll, Aela can see the cum on Dragonborn'], absent=['Lydia'])
check('trig: two wearers', TRIG_T, world(player_extra={'marks': ['face']}, actor_extra={'102': {'marks': ['belly']}}, los=[[101, 102], [103, 20]]),
      want=['Aela can see the cum on Dragonborn; Mjoll can see the cum on Lydia.'])
check('trig: marked NPC does not witness self', TRIG_T, world(actor_extra={'102': {'marks': ['face']}}, los=[[102, 102]]), empty=True)
check('trig: player is never a witness', TRIG_T, world(actor_extra={'102': {'marks': ['face']}}, los=[[20, 102]]), empty=True)

# ---------------- 0520 disposition (speaker Mjoll) ----------------
NPC = {'npc': {'name': 'Mjoll', 'UUID': 101}}
ANY = {'101': {'any': True, 'nearest': 'Lydia'}}
check('0520: sees Lydia', U520, world(vars=NPC, ded_any=ANY, actor_extra={'102': {'marks': ['face']}}, los=[[101, 102]]),
      want=['cum-soaked person you can see (Lydia), let your own arousal'])
check('0520: two seen', U520, world(vars=NPC, ded_any=ANY, player_extra={'marks': ['face']}, actor_extra={'102': {'marks': ['face']}}, los=[[101, 102], [101, 20]]),
      want=['people you can see (Dragonborn, Lydia)'])
check('0520: speaker in scene', U520, world(vars=NPC, ded_any=ANY, actor_extra={'102': {'marks': ['face']}, '101': {'scene': True}}, los=[[101, 102]]), empty=True)
check('0520: wearer in scene', U520, world(vars=NPC, ded_any=ANY, actor_extra={'102': {'marks': ['face'], 'scene': True}}, los=[[101, 102]]), empty=True)
check('0520: no sight', U520, world(vars=NPC, ded_any=ANY, actor_extra={'102': {'marks': ['face']}}), empty=True)
check('0520: DeD says nobody', U520, world(vars=NPC, actor_extra={'102': {'marks': ['face']}}, los=[[101, 102]]), empty=True)
check('0520: only self marked', U520, world(vars=NPC, ded_any={'101': {'any': True, 'nearest': 'Mjoll'}}, actor_extra={'101': {'marks': ['face']}}, los=[[101, 101]]), empty=True)

# ---------------- 0175 bio (subject Mjoll) ----------------
BIO = {'actorUUID': 101, 'render_mode': 'full'}
NEAR = {'101': {'present': True, 'self': False, 'wearer_name': 'Lydia', 'freshness_s': 120, 'locations': ['face', 'rectum', 'butt']}}
SELF = {'101': {'present': True, 'self': True, 'wearer_name': 'Mjoll', 'freshness_s': 4000, 'locations': ['thighs']}}
check('0175: nearby visible', B175, world(vars=BIO, ded_cum=NEAR, actor_extra={'102': {'marks': ['face']}}, los=[[101, 102]]),
      want=['## Who Is Nearby', 'Lydia is marked with cum, still fresh', 'It is visible on their face, ass, ass.'])
check('0175: nearby hidden', B175, world(vars=BIO, ded_cum=NEAR, actor_extra={'102': {'marks': ['face']}}), absent=['Who Is Nearby', 'Lydia'])
check('0175: subject in scene', B175, world(vars=BIO, ded_cum=NEAR, actor_extra={'102': {'marks': ['face']}, '101': {'scene': True}}, los=[[101, 102]]), absent=['Who Is Nearby'])
check('0175: wearer in scene', B175, world(vars=BIO, ded_cum=NEAR, actor_extra={'102': {'marks': ['face'], 'scene': True}}, los=[[101, 102]]), absent=['Who Is Nearby'])
check('0175: wearer list already cleared', B175, world(vars=BIO, ded_cum=NEAR, los=[[101, 102]]), absent=['Who Is Nearby'])
check('0175: self facts kept in scene', B175, world(vars=BIO, ded_cum=SELF, actor_extra={'101': {'scene': True}}),
      want=['## Your Body', 'old, faded residue', 'Cum runs down your thighs.'], absent=['Who Is Nearby'])
check('0175: OCum lists it -> no duplicate locations', B175,
      world(vars=BIO, ded_cum=SELF, ocum={'101': 'Cum runs down her thighs.'}),
      want=['## Your Body', 'old, faded residue'], absent=['Cum runs down your thighs.'])
check('0175: DeD module off -> DeD lists the locations as it does', B175,
      world(vars=BIO, ded_cum=SELF, ocum={'101': 'Cum runs down her thighs.'}, settings={'dedCumModule': False}),
      want=['## Your Body', 'Cum runs down your thighs.'])
check('0175: window closed', B175, world(vars=BIO, ded_cum=NEAR, prompt_show={'101': 0}, actor_extra={'102': {'marks': ['face']}}, los=[[101, 102]]), empty=True)
check('0175: other render mode', B175, world(vars={'actorUUID': 101, 'render_mode': 'short_inline'}, ded_cum=NEAR, actor_extra={'102': {'marks': ['face']}}, los=[[101, 102]]), empty=True)
check('0175: player is the wearer', B175, world(vars=BIO, ded_cum={'101': dict(NEAR['101'], wearer_name='Dragonborn')}, player_extra={'marks': ['face']}, los=[[101, 20]]),
      want=['Dragonborn is marked with cum'])

# ---------------- OmniSight 0105 ----------------
def scene(tid, actors, main, sec, desc, sexual=True):
    return {'threadID': tid, 'actors': actors, 'spectators': [], 'mainActorNames': main, 'secondaryActorNames': sec,
            'description': desc, 'intent': 'romantic', 'isSexual': sexual}
S_PLAYER = [scene(0, ['20', '101'], 'Mjoll', 'Dragonborn', 'Mjoll is riding Dragonborn (cowgirl).')]
noded = dict(register_ded=False)
check('0105: DeD marks listed', PORT, world(scenes=S_PLAYER, player_extra={'marks': ['face', 'vagina', 'rectum', 'butt', 'face']}, **noded),
      want=['- **Cum on them already:** Dragonborn: face, pussy, ass. Show it'], absent=['Mjoll:'])
check('0105: both marked', PORT, world(scenes=S_PLAYER, player_extra={'marks': ['chest']}, actor_extra={'101': {'marks': ['mouth', 'throat']}}, **noded),
      want=['Dragonborn: chest; Mjoll: mouth, throat.'])
check('0105: DeD not installed', PORT, world(plugins=['TT_OStimNet.esp'], scenes=S_PLAYER, player_extra={'marks': ['face']}, **noded),
      want=['**Active Scene:**', 'Mjoll and Dragonborn'], absent=['Cum on them'])
check('0105: nobody marked', PORT, world(scenes=S_PLAYER, **noded), want=['Mjoll and Dragonborn'], absent=['Cum on them'])
check('0105: no scene', PORT, world(**noded), empty=True)


# ---------------- settings ----------------
OFF = {'cumSight': False, 'cumBlockCommenterScene': False, 'cumBlockMarkedScene': False}
check('trig: all checks off -> DeD original', TRIG_T, world(settings=OFF, actor_extra={'102': {'marks': ['face']}}),
      want=['People feel the need to express their reaction to the cum covered person, and begin to make comments.'])
check('trig: sight off -> everyone free nearby', TRIG_T, world(settings={'cumSight': False}, actor_extra={'102': {'marks': ['face']}}),
      want=['Mjoll, Aela can see the cum on Lydia. They feel the need to express their reaction and may comment on it.'], absent=['No one else'])
check('trig: commenter scene check off', TRIG_T, world(settings={'cumBlockCommenterScene': False}, actor_extra={'102': {'marks': ['face']}, '101': {'scene': True}}, los=T_LOS),
      want=['Mjoll can see the cum on Lydia'])
check('trig: marked scene check off', TRIG_T, world(settings={'cumBlockMarkedScene': False}, actor_extra={'102': {'marks': ['face'], 'scene': True}}, los=T_LOS),
      want=['Mjoll can see the cum on Lydia'])
check('0520: all checks off -> DeD original', U520, world(vars=NPC, ded_any=ANY, settings=OFF),
      want=['When reacting to the cum-soaked person, let your own arousal'])
check('0520: sight off', U520, world(vars=NPC, ded_any=ANY, settings={'cumSight': False}, actor_extra={'102': {'marks': ['face']}}),
      want=['cum-soaked person nearby (Lydia)'])
check('0175: all checks off -> DeD behaviour', B175, world(vars=BIO, ded_cum=NEAR, settings=OFF), want=['## Who Is Nearby', 'Lydia is marked with cum'])
check('0175: sight off, person not listed', B175, world(vars=BIO, ded_cum=NEAR, settings={'cumSight': False}), absent=['Who Is Nearby'])
check('0175: sight off, person listed', B175, world(vars=BIO, ded_cum=NEAR, settings={'cumSight': False}, actor_extra={'102': {'marks': ['face']}}),
      want=['## Who Is Nearby'])
check('0175: commenter check off', B175, world(vars=BIO, ded_cum=NEAR, settings={'cumBlockCommenterScene': False}, actor_extra={'102': {'marks': ['face']}, '101': {'scene': True}}, los=[[101, 102]]),
      want=['## Who Is Nearby'])
check('0105: scenes off', PORT, world(scenes=S_PLAYER, settings={'omnisightScenes': False}, player_extra={'marks': ['face']}, **noded), empty=True)
check('0105: DeD marks off', PORT, world(scenes=S_PLAYER, settings={'omnisightDedMarks': False}, player_extra={'marks': ['face']}, **noded),
      want=['Mjoll and Dragonborn'], absent=['Cum on them'])

# ---------------- no OStimNet, no DeD: the DLL's stand-ins answer ----------------
NONE = dict(plugins=[], scenes=[])
check('none: 0105', PORT, world(**NONE), empty=True)
check('none: trigger (cannot fire, renders anyway)', TRIG_T, world(**NONE), empty=True)
check('none: 0520', U520, world(vars=NPC, **NONE), empty=True)
check('none: 0175', B175, world(vars=BIO, **NONE), empty=True)


# ======================= Natural pregnancy (community.snsextras)
L = os.path.join(EXT, "community.snsextras")
BIO = L + '/prompts/submodules/character_bio/0250_severactions_fertility.prompt'
REL = L + '/prompts/submodules/maras_relations/0010_pregnancy.prompt'

ANN = os.path.join(tmp, 'ann.prompt')
open(ANN, 'w').write(yaml.safe_load(open(L + '/triggers/ttm_pregnancy_announced.yaml'))['response']['content'])
for t in ('snsextras_pregnancy_suspects', 'snsextras_pregnancy_knows', 'ttm_pregnancy_announced'):
    d = yaml.safe_load(open(f'{L}/triggers/{t}.yaml'))
    assert d['name'] == t, t

PLAYER = {'name': 'Dragonborn', 'UUID': 20}

def preg(stage='none', **kw):
    base = {'pregnant': True, 'progress': 0.1, 'stage': stage, 'shows': False, 'moving': False, 'heavy': False, 'due': False,
            'recovery': False, 'cycle': '', 'father': 'Dragonborn', 'fatherIsPlayer': True}
    base.update(kw)
    return base

def pworld(**kw):
    w = {'plugins': [], 'player': dict(PLAYER), 'actors': {'101': {'name': 'Mirabelle Ervine'}, '102': {'name': 'Savos Aren'}},
         'nearby': [101, 102], 'los': []}
    w.update(kw)
    return w

def prender(tpl, w, trim):
    p = os.path.join(tmp, 'w.json'); json.dump(w, open(p, 'w'))
    try:
        r = subprocess.run([H, tpl, p] + (['trim'] if trim else []), capture_output=True, text=True, timeout=10)
    except subprocess.TimeoutExpired:
        return 9, 'HANG'
    return r.returncode, r.stdout

def pcheck(name, tpl, w, want=(), absent=(), empty=False):
    global passed, failed
    for trim in (False, True):
        rc, out = prender(tpl, w, trim)
        ok = rc == 0 and all(s in out for s in want) and not any(s in out for s in absent)
        if empty: ok = ok and out.strip() == ''
        if ok: passed += 1
        else:
            failed += 1
            print(f'FAIL {name} (trim={trim}) rc={rc}\n---\n{out}\n---')

FULL = {'actorUUID': 101, 'render_mode': 'full'}
OTHER = {'actorUUID': 101, 'render_mode': 'dialogue_target'}
LEAK = ('with child', 'pregnan', 'Dragonborn', 'father')

# ---------------- 0250 bio, her own view ----------------
pcheck('bio: conceived minutes ago -> nothing', BIO, pworld(vars=FULL, preg={'101': preg('none', progress=0.0)}), empty=True)
pcheck('bio: first signs, no cause', BIO, pworld(vars=FULL, preg={'101': preg('signs')}),
      want=['bleeding is late', 'She does not know why'], absent=LEAK)
pcheck('bio: suspects', BIO, pworld(vars=FULL, preg={'101': preg('suspects')}),
      want=['wonder whether she might be with child', 'not sure'], absent=('Dragonborn', 'father'))
pcheck('bio: knows, suspected father', BIO, pworld(vars=FULL, preg={'101': preg('knows')}),
      want=['is with child; she is sure', 'does not show yet', 'around the time she lay with Dragonborn', 'cannot be certain'])
pcheck('bio: knows, named', BIO, pworld(vars=FULL, settings={'pregPaternity': 'named'}, preg={'101': preg('knows')}),
      want=['The father is Dragonborn.'], absent=['lay with'])
pcheck('bio: knows, unnamed', BIO, pworld(vars=FULL, settings={'pregPaternity': 'unnamed'}, preg={'101': preg('knows')}),
      want=['she can only work out from whom she lay with'], absent=['Dragonborn'])
pcheck('bio: shows', BIO, pworld(vars=FULL, preg={'101': preg('knows', shows=True)}), want=['begun to round'])
pcheck('bio: moving', BIO, pworld(vars=FULL, preg={'101': preg('knows', shows=True, moving=True)}), want=['feel the child moving'])
pcheck('bio: heavy', BIO, pworld(vars=FULL, preg={'101': preg('knows', shows=True, moving=True, heavy=True)}), want=['large and heavy'])
pcheck('bio: due', BIO, pworld(vars=FULL, preg={'101': preg('knows', shows=True, moving=True, heavy=True, due=True)}), want=['birth is close'])
pcheck('bio: recovery', BIO, pworld(vars=FULL, preg={'101': preg(pregnant=False, recovery=True)}), want=['gave birth not long ago'])
pcheck('bio: cycle note', BIO, pworld(vars=FULL, preg={'101': preg(pregnant=False, cycle='menstruating')}),
      want=['(Private background, minor:', 'monthly bleeding', 'never goes into a memory'])
pcheck('bio: cycle notes off', BIO, pworld(vars=FULL, settings={'pregCycleNotes': False}, preg={'101': preg(pregnant=False, cycle='pms')}), empty=True)
pcheck('bio: not tracked', BIO, pworld(vars=FULL), empty=True)
pcheck('bio: short_inline mode renders nothing', BIO, pworld(vars={'actorUUID': 101, 'render_mode': 'short_inline'}, preg={'101': preg('knows')}), empty=True)

# ---------------- 0250 bio, others' view ----------------
pcheck('others: early knows, not showing -> nothing', BIO, pworld(vars=OTHER, preg={'101': preg('knows')}), empty=True)
pcheck('others: signs -> nothing', BIO, pworld(vars=OTHER, preg={'101': preg('signs')}), empty=True)
pcheck('others: suspects -> only pale', BIO, pworld(vars=OTHER, preg={'101': preg('suspects')}), want=['pale and tired'], absent=LEAK)
pcheck('others: shows', BIO, pworld(vars=OTHER, preg={'101': preg('knows', shows=True)}), want=['visibly with child'])
pcheck('others: heavy', BIO, pworld(vars=OTHER, preg={'101': preg('knows', shows=True, heavy=True)}), want=['heavily pregnant'])

# ---------------- MARAS 0010, mother ----------------
def prof(**pk):
    p = {'bio_father': {'name': 'Dragonborn', 'uuid': 20}, 'mother_partner': {'name': '', 'uuid': 0}, 'is_secret': False}
    p.update(pk)
    return {'is_pregnant': True, 'pregnancy': p, 'expecting_pregnancies': [], 'family': [], 'current_relationships': [],
            'player_co_partners': [], 'past_relationships': [], 'infidelity': []}
M = lambda **pk: {'101': prof(**pk)}
pcheck('rel: mother, conceived -> nothing', REL, pworld(vars=FULL, maras=M(), preg={'101': preg('none', progress=0.0)}), empty=True)
pcheck('rel: mother, suspects -> nothing', REL, pworld(vars=FULL, maras=M(), preg={'101': preg('suspects')}), empty=True)
pcheck('rel: mother, knows, no partner -> nothing (0250 says it)', REL, pworld(vars=FULL, maras=M(), preg={'101': preg('knows')}), empty=True)
pcheck('rel: mother knows, partner not told', REL,
      pworld(vars=FULL, maras=M(mother_partner={'name': 'Savos Aren', 'uuid': 102}, is_secret_for_partner=True), preg={'101': preg('knows')}),
      want=['## Who knows of Mirabelle Ervine', 'Her partner Savos Aren does not know yet'], absent=['is pregnant.', 'lay with'])
pcheck('rel: mother shows, partner knows (suspected: no certainty)', REL,
      pworld(vars=FULL, maras=M(mother_partner={'name': 'Savos Aren', 'uuid': 102}, is_secret_for_partner=True), preg={'101': preg('knows', shows=True)}),
      want=['Her partner Savos Aren knows she is with child.'], absent=['believes it is his', 'is the father'])
pcheck('rel: named, partner believes it is his', REL,
      pworld(vars=FULL, settings={'pregPaternity': 'named'}, maras=M(mother_partner={'name': 'Savos Aren', 'uuid': 102}, is_secret_for_partner=True),
             preg={'101': preg('knows', shows=True)}),
      want=['Her partner Savos Aren knows she is with child and believes it is his.'])
pcheck('rel: partner learns when she knows (setting)', REL,
      pworld(vars=FULL, settings={'pregPartnerLearns': 'knows'}, maras=M(mother_partner={'name': 'Savos Aren', 'uuid': 102}), preg={'101': preg('knows')}),
      want=['Her partner Savos Aren knows she is with child'])
pcheck('rel: unnamed hides who', REL,
      pworld(vars=FULL, settings={'pregPaternity': 'unnamed'}, maras=M(mother_partner={'name': 'Savos Aren', 'uuid': 102}, is_secret_for_partner=True),
            preg={'101': preg('knows', shows=True)}),
      want=['Her partner Savos Aren knows she is with child.'], absent=['Dragonborn', 'believes it is his'])
pcheck('rel: others, not showing -> nothing', REL, pworld(vars=OTHER, maras=M(), preg={'101': preg('knows')}), empty=True)
pcheck('rel: others, showing, tracked -> nothing (0250 says it)', REL, pworld(vars=OTHER, maras=M(), preg={'101': preg('knows', shows=True)}), empty=True)
pcheck('rel: others, untracked', REL, pworld(vars=OTHER, maras=M()), want=['visibly pregnant'])
pcheck('rel: untracked keeps MARAS timing', REL, pworld(vars=FULL, maras=M()), want=['is pregnant.', 'The father is Dragonborn.'])
pcheck('rel: untracked, others see unless hidden', REL, pworld(vars=OTHER, maras=M(is_pregnancy_secret_for_partner=True)), empty=True)

# ---------------- MARAS 0010, father / partner ----------------
SAVOS = {'actorUUID': 102, 'render_mode': 'full'}
def expecting(role, **ek):
    e = {'role': role, 'mother': {'name': 'Mirabelle Ervine', 'uuid': 101}}
    e.update(ek)
    return {'102': {'is_pregnant': False, 'expecting_pregnancies': [e], 'family': [], 'current_relationships': [],
                    'player_co_partners': [], 'past_relationships': [], 'infidelity': []}}
pcheck('father: before it shows -> nothing', REL, pworld(vars=SAVOS, maras=expecting('partner_bio_father'), preg={'101': preg('knows')}), empty=True)
pcheck('father: once it shows', REL, pworld(vars=SAVOS, maras=expecting('partner_bio_father'), preg={'101': preg('knows', shows=True)}),
      want=['## Expecting a child', "Mirabelle Ervine, Savos Aren's partner, is with child, and he takes it to be his."])
pcheck('father: knows-rule, she is sure', REL,
      pworld(vars=SAVOS, settings={'pregPartnerLearns': 'knows'}, maras=expecting('partner_bio_father'), preg={'101': preg('knows')}),
      want=['he takes it to be his'])
pcheck('father: knows-rule, she only suspects', REL,
      pworld(vars=SAVOS, settings={'pregPartnerLearns': 'knows'}, maras=expecting('partner_bio_father'), preg={'101': preg('suspects')}), empty=True)
pcheck('father: lover told (bio_father_knows)', REL,
      pworld(vars=SAVOS, maras=expecting('bio_father_knows', mother_partner={'name': 'Tolfdir'}), preg={'101': preg('knows', shows=True)}),
      want=['knows it is his; Tolfdir is her partner.'])
pcheck('father: untracked keeps MARAS', REL, pworld(vars=SAVOS, maras=expecting('presumed_father_unaware')), want=['takes it to be his'])

# ---------------- MARAS announcement trigger ----------------
pcheck('announce: held (default)', ANN, pworld(vars={'originator': 'Mirabelle Ervine'}), empty=True)
pcheck('announce: setting off', ANN, pworld(vars={'originator': 'Mirabelle Ervine'}, settings={'pregHoldMarasAnnouncement': False}), want=['Have Mirabelle Ervine react to finding out she is pregnant'])


# ---------------- no fact twice: 0250 and 0010 for the same woman ----------------
def lines_of(tpl, w):
    rc, out = prender(tpl, w, False)
    assert rc == 0, out
    return {l.strip() for l in out.split('\n') if len(l.strip()) > 12}
for label, w in (
    ('knows + partner', pworld(vars=FULL, maras=M(mother_partner={'name': 'Savos Aren', 'uuid': 102}), preg={'101': preg('knows', shows=True)})),
    ('knows, named', pworld(vars=FULL, settings={'pregPaternity': 'named'}, maras=M(), preg={'101': preg('knows')})),
    ('others, showing', pworld(vars=OTHER, maras=M(), preg={'101': preg('knows', shows=True, heavy=True)})),
):
    dup = lines_of(BIO, w) & lines_of(REL, w)
    if dup:
        failed += 1; print(f'FAIL no duplicates: {label}: {dup}')
    else:
        passed += 1

# ---------------- MARAS 0602 replacement: the note only above real sections ----------------
P602 = L + '/prompts/submodules/character_bio/0602_maras_relations.prompt'
pcheck('0602: nothing to show -> no note', P602, pworld(vars=FULL, subcomp={'maras_relations': '\n   \n  '}), empty=True)
pcheck('0602: others, nothing -> no note', P602, pworld(vars=OTHER, subcomp={'maras_relations': ''}), empty=True)
pcheck('0602: sections -> note above them', P602, pworld(vars=FULL, subcomp={'maras_relations': '## Who knows of X\nHer partner knows.'}),
       want=['Note: The relationship and family details below for Mirabelle Ervine', '## Who knows of X'])
pcheck('0602: stable_split full -> nothing', P602, pworld(vars=dict(FULL, stable_split=True), subcomp={'maras_relations': 'x'}), empty=True)

# ---------------- pregnancy module off (the DLL's settings as SeverActions / M.A.R.A.S have it) ----------------
OFF = {'pregnancyModule': False, 'pregSignsAt': 0, 'pregSuspectAt': 0, 'pregKnowsAt': 0, 'pregShowsAt': 34,
       'pregPaternity': 'named', 'pregPartnerLearns': 'knows', 'pregThoughts': False, 'pregHoldMarasAnnouncement': False}
pcheck('module off: announcement as M.A.R.A.S', ANN, pworld(vars={'originator': 'Mirabelle Ervine'}, settings=OFF),
       want=['Have Mirabelle Ervine react to finding out she is pregnant'])
pcheck('module off: she knows, father named', BIO, pworld(vars=FULL, settings=OFF, preg={'101': preg('knows')}),
       want=['The father is Dragonborn.'])

# ---------------- OStimNet's "already expecting" line, overridden while she cannot know ----------------
U503 = L + '/prompts/submodules/user_final_instructions/0503_snsextras_conception.prompt'
GM = L + '/prompts/submodules/character_bio/9999_tton_gm_snsextras.prompt'
SPK = {'npc': {'name': 'Mirabelle Ervine', 'UUID': 101}}
INSCENE = {'101': {'name': 'Mirabelle Ervine', 'scene': True}, '102': {'name': 'Savos Aren'}}
CLAIM = ('is with child', 'she is sure', 'Dragonborn', 'father')
pcheck('0503: conceived, in scene -> override', U503, pworld(vars=SPK, actors=INSCENE, preg={'101': preg('none', progress=0.01)}),
       want=['What Mirabelle Ervine knows of her own body (this overrides any "already pregnant"', 'no way to know whether she has conceived',
             'chances before still holds for her. She does not say, think or assume'], absent=CLAIM)
pcheck('0503: signs', U503, pworld(vars=SPK, actors=INSCENE, preg={'101': preg('signs')}), want=['bleeding is late', 'does not know why'], absent=CLAIM)
pcheck('0503: suspects', U503, pworld(vars=SPK, actors=INSCENE, preg={'101': preg('suspects')}), want=['begun to wonder', 'not sure'], absent=CLAIM)
pcheck('0503: knows -> nothing', U503, pworld(vars=SPK, actors=INSCENE, preg={'101': preg('knows')}), empty=True)
pcheck('0503: not in a scene -> nothing', U503, pworld(vars=SPK, preg={'101': preg('none')}), empty=True)
pcheck('0503: not pregnant -> nothing', U503, pworld(vars=SPK, actors=INSCENE, preg={'101': preg(pregnant=False, cycle='fertile')}), empty=True)
pcheck('0503: not tracked -> nothing', U503, pworld(vars=SPK, actors=INSCENE), empty=True)
pcheck('0503: module off (knows at once) -> nothing', U503, pworld(vars=SPK, actors=INSCENE, settings=OFF, preg={'101': preg('knows')}), empty=True)
GMV = {'actorUUID': 101, 'render_mode': 'tton_gm'}
pcheck('gm: conceived -> override', GM, pworld(vars=GMV, preg={'101': preg('none')}),
       want=['Pregnancy, as Mirabelle Ervine knows it (this overrides any "already pregnant" line', 'cannot know it yet. No one in the scene knows.'], absent=CLAIM)
pcheck('gm: suspects', GM, pworld(vars=GMV, preg={'101': preg('suspects')}), want=['cannot know it yet; she has begun to wonder'])
pcheck('gm: knows -> nothing', GM, pworld(vars=GMV, preg={'101': preg('knows')}), empty=True)
pcheck('gm: other modes -> nothing', GM, pworld(vars=FULL, preg={'101': preg('none')}), empty=True)

print(f'{passed} passed, {failed} failed')
sys.exit(1 if failed else 0)
