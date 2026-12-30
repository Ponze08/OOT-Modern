"""What each picture of the characters is made of: the renderer lights skin, cloth, hair, leather and metal differently.

The names given by the decompilation tell it for most pictures, the colour for the others; what neither tells is in
materials.txt. The numbers are those of default.shader.hlsl (ModernCharacter).
"""
import colorsys
import re

import numpy as np

NONE, SKIN, CLOTH, HAIR, LEATHER, METAL, HIDE, FACE, GEM = range(9)
NAMES = {"none": NONE, "skin": SKIN, "cloth": CLOTH, "hair": HAIR, "leather": LEATHER, "metal": METAL, "hide": HIDE,
         "face": FACE, "gem": GEM}

# People: what is not told otherwise is skin (by its colour) or cloth. The others (animals, monsters) are hide
PEOPLE = re.compile(r"^(link_(boy|child)|sa|md|km1|kw1|fa|zl[124]|im|in|ta|ma[12]|ds2?|bba|bji|bob|boj|ane|ani|aob|ahg|cne|cs|"
                    r"cob|daiku|toryo|dy_obj|ssh|hs|gr|sd|js|fu|bg|mm|mu|mk|ms|os|ossan|rs|tk|ts|o[ABE]\w+|ge1|gla|geldb|nb|"
                    r"ganon|gndd?|xc|rl|ru[12]|zo|kz|human|tr|tw|fish|torch2|blkobj|o[BE]\d+|human|mastergolon|opening_demo1)$")
DOWN = 8
STONE_PEOPLE = re.compile(r"^(oF1\w+|du|mastergolon|zo|kz|ru[12])$")  # Gorons and Zoras have a skin of any colour
DARK_SKIN = re.compile(r"^(ganon|gndd?|ge1|gla|geldb|nb|tw|xc|ik)$")
RULES = [
    (FACE, r"Eye(?!Boarder)|Mouth|Lip(?!s?Pattern)|Teeth|Tongue|Smile|Grimace|HairFace"),
    (GEM, r"Jewel|Gem|Earring|Crystal|Gillete"),
    (HAIR, r"Hair(?!Skin)|Beard|Mou?stache|Fur|Mane|Brow|Curl|Braid|Sideburn|Feather|Tail|Fringe(?=Tex)|FaceHair|MaskHair"),
    (METAL, r"Metal|Armou?r|Sword(?!Grip)|Blade|Gauntlet|Clasp|Buckle|NoseRing|Plate|Hookshot|Chain|Gold|Spike|Pauldron|"
            r"Hilite|ShieldFront|MirrorShield|HylianShield|IronBoot|HoverBoots(?!Feather)|Rivet|Bracelet|Armlet|Crown|Diadem|"
            r"Horseshoe|Pitchfork|Glaive"),
    (LEATHER, r"Boot|Belt|Shoe|Sandal|Strap|Leather|Sheath|Bag|Saddle|Sword|Shield|Slingshot|GripTex|Ankle"),
    (CLOTH, r"Tunic|Cloth|Skirt|Sleeve|Collar|Pant|Shirt|Cape|Hat(?!ch)|Dress|Robe|Apron|Vest|Undershirt|Sash|Trim|Veil|"
            r"Turban|Bandana|Waist|Fabric|Jacket|TubeTop|Crotch|Bodysuit|Sweater|Uniform|Fastening|Pocket"),
    (SKIN, r"Skin|Face|Nose|Nostril|Ear|Hand|Finger|Neck|Arm|Leg|Foot|Toe|Chest|Torso|Body|Head|Belly|Knee|Elbow|Thumb|"
           r"Navel|Cleavage|Breast|Jaw|Tattoo"),
]
RULES = [(kind, re.compile(rule)) for kind, rule in RULES]


def mean_colour(rgba):
    px = rgba.reshape(-1, 4).astype(np.float32) / 255
    solid = px[px[:, 3] > 0.5]
    return colorsys.rgb_to_hsv(*(solid if len(solid) else px)[:, :3].mean(0))


def is_skin(folder, hsv):
    h, s, v = hsv
    if DARK_SKIN.match(folder) and 0.02 < h < 0.16 and 0.45 < s < 0.9 and 0.25 < v < 0.8:
        return True
    return 0.03 < h < 0.18 and 0.14 < s < 0.62 and v > 0.62


def material(name, rgba, known):
    """known: {"object/picture": material} of materials.txt."""
    if not name.startswith("objects/"):
        return NONE
    _, folder, file = name.split("/", 2)
    folder = re.sub("^object_", "", folder)
    told = known.get(f"{folder}/{file}")
    if told is not None:
        return told
    every = known.get(f"{folder}/*")  # for all that is not eyes, metal and the like
    if every == NONE:
        return NONE
    if folder.startswith("gameplay_") and not re.search("gLink|Hilite", file):
        return NONE
    people = PEOPLE.match(folder) or STONE_PEOPLE.match(folder) or "gLink" in file
    for kind, rule in RULES:
        if rule.search(file):
            # The rules of clothes and hair are for people; the skin of a monster is hide
            if every is not None and kind in (SKIN, CLOTH):
                return every
            return HIDE if kind == SKIN and not people else kind
    if every is not None:
        return every
    if not people:
        return HIDE
    if STONE_PEOPLE.match(folder) or is_skin(folder, mean_colour(rgba)):
        return SKIN
    return CLOTH


def direction(rgba):
    """The way the strands of a picture run, 0 to 15 for 0 to 180 degrees from its width towards its height."""
    x = rgba[..., :3].astype(np.float32).mean(-1)
    x = x - x.mean(1, keepdims=True)  # without the band of light painted across the strands
    gy, gx = np.gradient(np.pad(x, 1, mode="edge"))
    xx, yy, xy = float((gx * gx).sum()), float((gy * gy).sum()), float((gx * gy).sum())
    if np.hypot(xx - yy, 2 * xy) < 0.35 * (xx + yy) + 1e-3:
        return DOWN  # no clear way: hair is almost always drawn hanging
    way = int(round((0.5 * np.arctan2(2 * xy, xx - yy) + np.pi / 2) / np.pi * 16)) % 16
    return DOWN if abs(way - DOWN) < 2 else way
