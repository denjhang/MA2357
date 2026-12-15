"""Check MA5 FM and dry buses against original x86 captures."""

import argparse
import binascii
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


# Keep the original archive paths alongside the expected content identities.
# A model label or a title alone can select a different arrangement.
PRIORITY = {
    "LG/KG920/Shape of My Heart.mmf":
        "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37",
    "LG/LF1200/You & Me/Every Breath You Take.mmf":
        "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc",
    "LG/LP4500/You & Me/Every Breath You Take.mmf":
        "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8",
    "Samsung/SGH-Z130/Let's Drive.mmf":
        "bf810fd76a2783d9879db5d040c9925d2c871dc86644c3b02be3f40bab11e37f",
    "Samsung/SPH-W4700/Ringtones/04 - Club Dance/37 - Speedy Highway.mmf":
        "049317182ccfac280a583daf6d51522faf94613e482490a926848d15e11ba94b",
}


# SHA-256 of the host stereo s16 payload through the exact score end.
HOST_PCM = {
    "dd2a5a070fac8df9a7a68737e0d7ced232567aded4e4cbe63a2bf5c7c5c3dd25":
        "98068423e51eede41094563caaf5931fea42cc981d8c94dfb10602480476ee2c",
    "99ac4723a956c7854c60a2be108e5a298085bbb5954f736243ff64ee778b1f23":
        "7fb00352adb7126396638952c7f70dc44a2a711f30f57bc3cc471cfe9d4ea5a2",
    "a8cef0a5810123bb60805eb21440d09ecc21fd830deedc1892c5a3bf8899b82d":
        "06ef2c98e03b5e9d1c57ac243d1256a5064e4a8ce448247113d12c8aac26117a",
    "35fe7491f100b09ee8b40f3b1a25d85ae5661c8d570fb1a171dba563d3d94084":
        "215c9c0398dd7cd2e7b50799b95295d80045e8f1b8db958182c66f167e46c171",
    "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37":
        "0142e187e90caaef61c08aac2aca7d91936e7c8988cd0b3919781deb5c77339d",
    "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc":
        "1f89e44222382c502a805384f1f2193b31a549ee08add81f136bd1056e09f770",
    "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8":
        "0a16b28a1333878a530114a627915ed5d77bc99082da3f1203d3dd320be08ecc",
    "bf810fd76a2783d9879db5d040c9925d2c871dc86644c3b02be3f40bab11e37f":
        "dd6e6d8b40e3d045a58c4523ca92f6cc0d5c2680cd3ba99a818ab8c706b80fff",
    "049317182ccfac280a583daf6d51522faf94613e482490a926848d15e11ba94b":
        "f7d9e8e210edf1460e507c2a068dc58e38dabe5e3dc2f9947b8df8ef009dae5b",
}


def priority_scores(root):
    scores = []
    for name, expected in PRIORITY.items():
        path = root / name
        actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual != expected:
            raise ValueError(f"Wrong input for {name}: {actual}, expected {expected}")
        scores.append(path)
    return scores


FULL_SCORES = {
    "dd2a5a070fac8df9a7a68737e0d7ced232567aded4e4cbe63a2bf5c7c5c3dd25",
    "99ac4723a956c7854c60a2be108e5a298085bbb5954f736243ff64ee778b1f23",
    "a8cef0a5810123bb60805eb21440d09ecc21fd830deedc1892c5a3bf8899b82d",
    "35fe7491f100b09ee8b40f3b1a25d85ae5661c8d570fb1a171dba563d3d94084",
    "a40a93a0c6d9731f31464fc3fe3e36d006b997a2a678f27fd38120885fc3a953",
    "608fdcdb305539770a9703e7c79f3fcc7523c540993512651db06c7c5539841a",
    "495133ffb115749847f55027c2bc0a6d821e4a23a201896156b42213e9992f50",
    "d2a01fb55b7b72e41e3a31c5f753bd69c6a19564d2d2b12782e3eea6ba227bdd",
    "e74dc937f7a7cbf44dffe31f4657490237328d00f0fb94db87adb3293fefb249",
    "126c77ea0a1c630a83eaa02fc63d850df02f3553bbd580214fcf18580eef85a4",
    "3a439b64905e2967c96323844b21dfb558e5bac7f1b58f3df6c82cd2903ea62d",
    "25fd153ac7ee4dedba5519de5233260e26691a5231db47ec48a6a9fa1b3813f9",
    "24a2b474dff117c56f294d29c9a77e698db6604ff72f517707a494617887825f",
    "b37c34c4576cc7244c18c1eff0469051bf44b75c1a2d52152a734e15cb6862ec",
    "5554cbd90d119f5d5d1edcad2b493522d37a65eedcd35a8494bc381688761dd6",
    "f6e5df200c9ad14c57881ad755bd95782b5b1c12bc12e3be30f16c8f67c7bbde",
    "049317182ccfac280a583daf6d51522faf94613e482490a926848d15e11ba94b",
    "ceb1ef02e31b32c4d943497cb7868ffff3e76f0974c5edb3eb4e0ab2a96c77b1",
    "5d30c566246de83acf1967b1f1354ff683f2d1c30f5323af35c241cd62deba42",
    "603808804736163f46c0c88f7b2469edddbee0b05cfdc25d1b777d7becc19782",
    "0d2139bfd39e88919016a502aac534baa03cd4bda448091b4bd3f5bf49c69821",
    "c7fec86564e47d96b35192d56a7041cd4ee644fa75efb34556ccca977c3c7494",
    "1692159bec2e28f18cab42c6d02624b2ec9644b964d3d0a53f3752b25c24cc03",
    "96c3d7612e6fad93af1fc014ebb54ab9fd8cae48b31a049d94ccb379f639b6fd",
    "3323fa312a5223ec42d851b320ae66e92d8db9611254f663fcbd37e39211b4ab",
    "4e972455e8499187c73400346cfd5bc4e7bee0807392e6a0739032d52b99787c",
    "ec486b576d8e0ee13a4568db8aa996345ab4b757d16263813ca284dfa87e9b50",
    "973ae576d6b210f11c9676309311514f4a1c60098bf800dc2da628f08392feb0",
    "48fef720393e9b9c61dfe2d286862ae6a8c828de80d0cfc0a9fc04fa9f8d84dd",
    "542ec70a016fd3821439a328a3110971af8786af4d58c248145ca41dde567cef",
    "ee8eeb068b1b21f681bdf85db6cb4c955c986869e389f0c9d77e928731db481d",
    "3a21d74ba0c6c44ba66b81f86b45bfc0c9d8f9f272784da45167b5d118c8773b",
    "6b10ec96b408e021bb54deeda8fffdd577edaf872810427006f01b85f2e07811",
    "88bfededf6035c0947abc9537cced31265753ca0cfddb670f7d669dc7735b634",
    "686a798d81744b833771b90fe848edcedd75bd44b740fddf23fa3fd650fafb7c",
    "0de1e368d80df4d0feccbe46e4b8e2189c19fbaf4425b8ac38ede8c347a10148",
    "640314e15c0928ab8ebbe78de7548296894ac433fca1b9da6ae81e084d51c750",
    "82c7047f11df83f1bbe3dc68c75acf9349115dc445962288966e7c2b79d42bc5",
    "36d077e741941f50a62705f3eee80d3ebf3205c4f60a55ee8aa99e10dcb61242",
    "63017799b12d7490c0029618a89595c23d6a29fd62c7356a6799776af284e855",
    "8b030b4989c721c5a42c9ba727dc1634b2967b13a835502f2916ab99675188ac",
    "088b0effdbd24f098cc3d2b324c2e9b9acdedc30f5a5453502e481a5784f02f2",
    "46bec90d350e63cd0cb21c98cd8e4ed51ff759d4f7c7c1e4602e82beeface620",
    "00e6292e028cea35a5b272b3a2ab6f6541ad156d746840145878c3c0661d5c71",
    "af91658e5930f7a55056c6c6ceab15723a1df34cac7112c84bd2853559f859a0",
    "07eb3162e6bfe906e3451dbca73910e56995ed73c1f0a15dfc02c847d91259b5",
    "fee49f65768b22dea0e40e61275c0a3d187e654f2447641c83fb4cd6cf9332cf",
    "1030d1dc1e84b0f36f05a76ecbdeefa087230e99858b03ac6ff9a160013d08b9",
    "a9f52d0ad7787cbba15def911e4580861b58906089cef938ed1bc8120eee587b",
    "05225984aaa3620ff559826e830daf721133e1a5d2b5526698c88a44cb292545",
    "8239028450e3b7422741b9003b348a57df8b692f6299492c4f90fee98858e315",
    "06423efe3a68ad99eb1507bfde7085fc6e293fc3711a20a1bfd32bd5bc1d57a6",
    "e05b4e0a82063390bb431be7ab72f56e721422a8bd69f1079262a4f8a657b05e",
    "2c1b7333f6067a5178a89a77dd82fb176c5eab252f6d05b0957bd66f00a40650",
    "da78d9881235bc080c971117736025c5665fa3ad68c918a1a8f5d7f07af058aa",
    "49cbb7c65a2f02dd071400467b6bd1ee21099dcd6b2351fef81dd8a69637d4d2",
    "15fc611acd9f75606e00c87c558a6fca1ac47b7a61048a744b021c0eafbd9cf4",
    "486d0f312dc753b1302e46a8344f2083d673c9a461b345d711aa8d24cb9ad83a",
    "8b03dd95601c3230afdb672ebac927411f8b47c259d66dbff5b8cacbc769ced5",
    "59f65933732b5a18b271d76c25ea158ea2dd4a39fc1485b359b530e138fce475",
    "fac9b783171ee8f177f762fc7f56cd37d13decef1e2d1afee1f5566f8a1c44fe",
    "e19da13e22e4eb11caf399d38553495cd4de4311c56bf0fa9c27aebd73392ecc",
    "d2af5af3833db98b7e26201645ef7690e2e82df9fb47cb1e76282b9cb419d356",
    "f8d089dde61a9b1a8d25e972ece6a8c7f4b85ca52af3fac6cb779df4f5a11403",
    "cacd226dd0196d32c7d5f94775b99d680ecd30428cacd53241c48b79eec3a0ac",
    "ca41b5ff74cc00384c990468788113bbaa6d732f7afa43fd495e815434fb791c",
    "c0866040baaaaca2c0918191d6bf4c8f1408fe1556928101918fc01c31b354e8",
    "210c3dff3ad76b38238e75f1f82543abec676c4d15c43a4f2093a38880d32ff9",
    "90a70e29ea8e95981d8066cc56460c671dd848b3781a8eb15222f1bad96fabed",
    "7a80146387a1430e43382f2d43c24029a53a290b1a020fbd67cc7b3a951a79b3",
    "02786f5b7fb69d6833b707816b7e47f4ca49b0dd9441b1ebb562608f7582deb6",
    "fa1c538338b459482f33dbf506059f02360c2f80379b1729c3824f3f3ace1fea",
    "52bda8b99b01de00a7a3a9600f1ac2a0881045d2fd1ef492bd230a56ce922694",
    "ff2a7601ad144484a123f9e71be6a1e61840a06d7609107d5d86cba9c3da3238",
    "f37b3d4d00f0aa846b4087fbcd6018f13a586bdc3c0462ea51b640b31ffd29e1",
    "ea8ff5d91e2d09a5d7ae4265837d06e1edb23351850c4af6749b9bb22ea8e696",
    "dd62c4152aaf9369701ebb69a0ca8a97c974b4ee327257b3533c2ff7b05136af",
    "c1891e50e15a64549356dfa2b0aedce8108d8a322a3b6131c7d92e23535563dd",
    "b8b3cfbf6201e067fb3b9d05a5507dd50fc3ed0026680979a6592fcd98c53444",
    "934e9abe27d5bfb0d0c2f595500829fadcde0a361926ca1be3045bef475cbe58",
    "8e9edaa1ecda74c5d44fb5b027668ca4be721dc4a2621acf74f3f2c868781067",
    "48b8dcba7ca01b5e4fe51ea386d8169eda94adbd9ca3a3b30a1270a23c05648c",
    "2270b0e77f9ed19b7c1ffe66210b5269e9930ead8147bfec74ed56db9d3a7ea0",
    "0bc177e54f88cc67ca664f04dfa261618d24973333c15d7d58ae31a90f19ae56",
    "e03bc698f6189a3eda3657ab7c18ea89462c329b41a89e5669e36e2bae33faed",
    "609875c400e83007f27ace6e9cc037b74ad3a97cc45f9dceebdfc8a01111c7c1",
    "98c3746158ff81fc9df332aa003c1eb83557301f2497194b67158eda05cbb995",
    "9aea3c4b28398638d2c19298fb42ad7be51a060daddecb3bc72532e57dc1f76b",
    "af1c76b840f0b974272a16cae663784f2d6467aa58e60d9e0fd8c50e7985ed85",
    "bf810fd76a2783d9879db5d040c9925d2c871dc86644c3b02be3f40bab11e37f",
    "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc",
    "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8",
    "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37",
}

CAPTURES = {
    "dd2a5a070fac8df9a7a68737e0d7ced232567aded4e4cbe63a2bf5c7c5c3dd25": (
        1144032,
        "09d49c1b3bb7be9d9f1840103f6a9ed1c3804cc74d46c0b4a5ae2e91c64e7fd3",
        "09d5c201e80732ed18bb36d2ac0226077fd463e57fbe097b0d2ca6faf5591123",
    ),
    "99ac4723a956c7854c60a2be108e5a298085bbb5954f736243ff64ee778b1f23": (
        1144032,
        "5d654f05c611b8c810a4eb5de06afcaaeeaadecb34e02b49956589c69c54f591",
        "8e215a64bc2df8598587bddd3948ae3923064657fb959380165e9bcecb54205c",
    ),
    "a8cef0a5810123bb60805eb21440d09ecc21fd830deedc1892c5a3bf8899b82d": (
        895968,
        "acb10e392c2e403ffc8f7fb5b0742112d5ed3ba4c28424e603ddb94d2e8b2105",
        "0c18442471d874ed2a66700c167098dbd9ea44472145be7a8d4536cad5b06267",
    ),
    "35fe7491f100b09ee8b40f3b1a25d85ae5661c8d570fb1a171dba563d3d94084": (
        1144032,
        "5d654f05c611b8c810a4eb5de06afcaaeeaadecb34e02b49956589c69c54f591",
        "ddb13870bdfe3145c454e025ebf18d13b68a40e020304c78c433c79eddde3d25",
    ),
    "a40a93a0c6d9731f31464fc3fe3e36d006b997a2a678f27fd38120885fc3a953": (
        6014832,
        "099381641d5c796f4ccf862d9814444f831784b527ad4bcb6c98722722e30fcd",
        "0cf7fa8b03955b8df1909f031d1e21cf02d895b7ca7a98319cbd8369f4441705",
    ),
    "608fdcdb305539770a9703e7c79f3fcc7523c540993512651db06c7c5539841a": (
        1535856,
        "330fa68265758c74e6ae7585d072043f8fc93badf54dd0b05425574b6dd0c252",
        "9985a5943be170331ec66af991964a115644ea8419a9d145d2fff5c2895d361d",
    ),
    "495133ffb115749847f55027c2bc0a6d821e4a23a201896156b42213e9992f50": (
        2519712,
        "dd6f2070df5b2da24a720afd8ff5f0d11cf12b9b97dc12f3b4145c9cd8e347b9",
        "556f1fcdb2286a11de3ca50f1d3803c67f3465b959e139f4d37db889b70e4c6e",
    ),
    "d2a01fb55b7b72e41e3a31c5f753bd69c6a19564d2d2b12782e3eea6ba227bdd": (
        2396448,
        "28bde2d49f3b00f000290713d152f8402d9a4cfcd682a0e2e69fa9b29b3b44c5",
        "1298ade4badcb1208cc3d569a35759da4d4a64197e837da95430aaf6a3bc8e7a",
    ),
    "e74dc937f7a7cbf44dffe31f4657490237328d00f0fb94db87adb3293fefb249": (
        1535856,
        "330fa68265758c74e6ae7585d072043f8fc93badf54dd0b05425574b6dd0c252",
        "9985a5943be170331ec66af991964a115644ea8419a9d145d2fff5c2895d361d",
    ),
    "126c77ea0a1c630a83eaa02fc63d850df02f3553bbd580214fcf18580eef85a4": (
        1343856,
        "bebbb4c1691d2333d03e96f2bd19c5e84bef845928020f93acd5a20d366e2af6",
        "b047d871e3718c9628cf720fc436b521f5bacbb4c006cdf7e1290f80101ee6a6",
    ),
    "3a439b64905e2967c96323844b21dfb558e5bac7f1b58f3df6c82cd2903ea62d": (
        1270896,
        "054e0bb1a48d64e1341edf1066d8d0075a15baee0b9425712b3ac1a7d61df499",
        "fbd6fcdfe1b449e6fb2f3bf8bcad6aa74e2b2e7af67c44424a5cabcd592274a2",
    ),
    "25fd153ac7ee4dedba5519de5233260e26691a5231db47ec48a6a9fa1b3813f9": (
        3893712,
        "74347848b73e37fb453cca3b3d6f3aa8e0df2fb1c9342378b038185c5bd5b1ac",
        "23f8dce8c2ae1e3f3d54f266fe03a947500e7406c709f3c985c063eb4afd53ee",
    ),
    "24a2b474dff117c56f294d29c9a77e698db6604ff72f517707a494617887825f": (
        850080,
        "9ef3a86796e9c527ddc1c3925a3b45b9bda9057c5f1b0189c3afa8118393810b",
        "c27b7e8aee982e78341e45914ced14e6ad3bcedab3fb86179650642b204bd878",
    ),
    "b37c34c4576cc7244c18c1eff0469051bf44b75c1a2d52152a734e15cb6862ec": (
        153600,
        "23bad6a1e57efa527b0b09cf5f44a3a367247c7f5adc73ec371f1fabab3c9b07",
        "23bad6a1e57efa527b0b09cf5f44a3a367247c7f5adc73ec371f1fabab3c9b07",
    ),
    "5554cbd90d119f5d5d1edcad2b493522d37a65eedcd35a8494bc381688761dd6": (
        61440,
        "be4481ff8d6cf5d03132fe333186ff65057ce36871b4e216889a48b0181a2681",
        "45e03a8916e10ab5c84ec1940610e8cbaf1e58a1b84b84f00021200fc7d3006e",
    ),
    "f6e5df200c9ad14c57881ad755bd95782b5b1c12bc12e3be30f16c8f67c7bbde": (
        1660416,
        "d0663e4ca59aed91a6b5f9031c786e70df1d7a1ffc64400f85e3e81f3c018d1b",
        "5afca98773f45743106d2b680f48855379905e78d15d2228f7b8f01f1d2667f9",
    ),
    "049317182ccfac280a583daf6d51522faf94613e482490a926848d15e11ba94b": (
        3121200,
        "f63f21ff45c4a6c36a6612fede0ab22818b0715e86eae7fbfb84064cd607937b",
        "4d9496a2fbebdd734335d74851622be89092996a369e7590c32f0cb88c1c58db",
    ),
    "3a21d74ba0c6c44ba66b81f86b45bfc0c9d8f9f272784da45167b5d118c8773b": (
        1152672,
        "52598912858af48178772e43f179f0f4630531d0e61baa0c2df1c8f28f47a71c",
        "0e1c335258628e8f26ab355c4a41c4b200e297cd9e8b75c8344be29c1e1c7e9e",
    ),
    "6b10ec96b408e021bb54deeda8fffdd577edaf872810427006f01b85f2e07811": (
        1683264,
        "78c4c6025524a114a029a533c4240384eec32fdb75c8e1c7c8a1a9ba668d71f4",
        "0d11a51fb3ce2ba4897a25bcc1a35b75cdf1983058d30fce78ecb48c095b98d3",
    ),
    "686a798d81744b833771b90fe848edcedd75bd44b740fddf23fa3fd650fafb7c": (
        2142864,
        "60bd9bea05a18520405bc2eea46f8c7b690679378b47aff597bfabb722d6ee12",
        "bbef09d3f7a6cd9e0c4b1b965ce13b6e14114c3260a35077297256e30c71bd37",
    ),
    "46bec90d350e63cd0cb21c98cd8e4ed51ff759d4f7c7c1e4602e82beeface620": (
        1153440,
        "a8e6b5969929b4704677d7be982889f7e14d68512af4a8148a2ddb860a75b21b",
        "afd8ec729532688daa963227005fed051f74f02d86e9bb74c1fed7eeb838c007",
    ),
    "00e6292e028cea35a5b272b3a2ab6f6541ad156d746840145878c3c0661d5c71": (
        620688,
        "6f18d29e90188bb407391c5068d0708f44927c0d87a7261613461c56990b93ce",
        "96049fc08e109f1f36e4f02c32d7eeed13acbbb3a51ab4daec40b485c1f58877",
    ),
    "af91658e5930f7a55056c6c6ceab15723a1df34cac7112c84bd2853559f859a0": (
        329088,
        "7d725968fe6616ed0988f14e288130d661e90b40d014c83a68d1e367e24324f3",
        "a582d7c60e93cab29d15dd475a6ea5872b5a5efa7cd911b8048fb0f50d048799",
    ),
    "07eb3162e6bfe906e3451dbca73910e56995ed73c1f0a15dfc02c847d91259b5": (
        283200,
        "57a0633b9e5a81fa714488b9be4919f3b391b98dee82d9fc7e6d9485637c6f85",
        "fc86a82ff37712d4c6f61a6a04820e999618cdedbf04f9d4eb8ef4ec785d0d49",
    ),
    "fee49f65768b22dea0e40e61275c0a3d187e654f2447641c83fb4cd6cf9332cf": (
        240000,
        "b51f2411eed35f26f6ec8a7040f2bd6a4df25080b76f2c90ea2be05591b55295",
        "b51f2411eed35f26f6ec8a7040f2bd6a4df25080b76f2c90ea2be05591b55295",
    ),
    "1030d1dc1e84b0f36f05a76ecbdeefa087230e99858b03ac6ff9a160013d08b9": (
        77568,
        "f6a116a6d8278a8986a937dc814b5e83fdf1475489d893f89d8764b0d0146ec9",
        "bedef2b9783fae4fe39cb8ca75f66990dc1187b395e10657dd3aa46009950e4a",
    ),
    "da78d9881235bc080c971117736025c5665fa3ad68c918a1a8f5d7f07af058aa": (
        47808,
        "f0cd749081c49ec356f0488d34c72a672450a9dae87e83e44c45613342198f21",
        "8cde0c03e495b7028f4b3105e9892976483fd6cbd34f91e4ddae15f462b1377a",
    ),
    "49cbb7c65a2f02dd071400467b6bd1ee21099dcd6b2351fef81dd8a69637d4d2": (
        64320,
        "a5fa7ff255a68db443640a3135ae3a0101056b6e989e1167a71b3bf9274158d4",
        "b0c15a433b1a935a6e76befcddcb837c0f6197e55b2eb35061dec8e8dae690f5",
    ),
    "15fc611acd9f75606e00c87c558a6fca1ac47b7a61048a744b021c0eafbd9cf4": (
        64320,
        "0ce66377d492e097167dd72719eea268e3558cc124bb5e5f7b3b5e9fa0dca5fe",
        "09b6f3e83eecfe8f47534d646037cf8bd97a370c1bf6647deb3f96ba0f202979",
    ),
    "486d0f312dc753b1302e46a8344f2083d673c9a461b345d711aa8d24cb9ad83a": (
        63744,
        "1e2b42adc38dff8fce0b33bc9e049e24cb8e372196efcf7d757ba276c18edf0d",
        "c384ba09d0fc485be0a60004e0e78b287e75da7d7a60ecee1b1d1030e1df829c",
    ),
    "8b03dd95601c3230afdb672ebac927411f8b47c259d66dbff5b8cacbc769ced5": (
        63360,
        "ee1a88d21b49f249a801e314f169415b237a45713a362a178cd1dce1b397faa9",
        "09ef1558554c686f625ec2c54deaf542750f8d9b0e0be8477d5b360738d60867",
    ),
    "59f65933732b5a18b271d76c25ea158ea2dd4a39fc1485b359b530e138fce475": (
        63168,
        "77925a82a47b4c9520b2f54ffcddfec560192c7a69053d0d40c977d71c88814e",
        "9ea6d5248367d7db88941f48b9f4b8ff85b110355323d92b19927fabc1f5267e",
    ),
    "fac9b783171ee8f177f762fc7f56cd37d13decef1e2d1afee1f5566f8a1c44fe": (
        49920,
        "ec5b7cecefe10f0e3821953f6df6dcca65112667c2032ae50bb2bfcbccaea9e8",
        "e7181b9ea4cf24ed6a40b53e5e3da17f6ea08473813094952a76d6cc97a2db34",
    ),
    "e19da13e22e4eb11caf399d38553495cd4de4311c56bf0fa9c27aebd73392ecc": (
        49920,
        "d60e3eb31e9c4f42c667e8fbed6992477894574df387a44fad3fd0041aeb6e54",
        "d8203b5e13cd05db002eccdf8317bf67a5a6b75a44f7865e3dfc4ac2da2ef3ab",
    ),
    "d2af5af3833db98b7e26201645ef7690e2e82df9fb47cb1e76282b9cb419d356": (
        49920,
        "ea634646a4db8e5394d06a54ef33049af881d19055894bc9a835f00fb111bd88",
        "14acd07e281f18a04c111f2905fc99db58a040c2c700a8190b21b25b56fbcae9",
    ),
    "f8d089dde61a9b1a8d25e972ece6a8c7f4b85ca52af3fac6cb779df4f5a11403": (
        45312,
        "77fc40fdff90ffe814efb270686341dd682e6509ba6926db73c25709fba7707b",
        "37ae88f99361b2a9269012934db72dbc5e01c85cc835ac08bde5fc2cfcd81b71",
    ),
    "02786f5b7fb69d6833b707816b7e47f4ca49b0dd9441b1ebb562608f7582deb6": (
        192000,
        "e4b6df3c788ccd69041e71fadf49121855c36ce2226bae6f4ddcda15885b337c",
        "e4b6df3c788ccd69041e71fadf49121855c36ce2226bae6f4ddcda15885b337c",
    ),
    "90a70e29ea8e95981d8066cc56460c671dd848b3781a8eb15222f1bad96fabed": (
        200448,
        "8976293fd1f877f8af6a3de3d155e91a8eb7b453194e0dab7aab475f25eace16",
        "53683a4a5f57afec7b6dcd8541ba6ab6dc0b55a8b120d8c5510cd129ac6bf124",
    ),
    "603808804736163f46c0c88f7b2469edddbee0b05cfdc25d1b777d7becc19782": (
        4252896,
        "086fad57fc4f80735caf8fa94f5d0b3cbf8378a6a8ca8e6168e9a6e1d22ad550",
        "ad3fe91fe1341abe0e318dc62cc60b452978aee2d36c04d2455b9dbf390033ef",
    ),
    "210c3dff3ad76b38238e75f1f82543abec676c4d15c43a4f2093a38880d32ff9": (
        606288,
        "20ad30e8184714bb7e697d580e08ff2dbc3ec123d3310fa2d74412d2750d669e",
        "d4e4ccc35dd62a31c2a651ab41ee29b9581ea7a3978ef83bf7a411c0c9f4836f",
    ),
    "1692159bec2e28f18cab42c6d02624b2ec9644b964d3d0a53f3752b25c24cc03": (
        3091824,
        "200b31b870f1062dbd4bc4c0b51cdbefa5027fd4832152c2374842eb6cdad200",
        "e314745bcc42c2ce2914f0fb4459efc893003be40116628fe3ad8d35fce013dc",
    ),
    "0d2139bfd39e88919016a502aac534baa03cd4bda448091b4bd3f5bf49c69821": (
        2480928,
        "572ecff0e1f6e6ff8384fd8f0590a6d437e98459ae4771ca14124455f44bf184",
        "ca5d6fdf0d7c246af94ca4dce3dfa7c3089d7efcfd82918ddc77df145d7d79e0",
    ),
    "fa1c538338b459482f33dbf506059f02360c2f80379b1729c3824f3f3ace1fea": (
        143808,
        "168fb6975bb8c40cf803e99a89195ca71ae013293438755b18f2ad9c6b338514",
        "f961535022ed3657506aad99ea3ccdcdd3869025b0dabc795cfe66aeb0503938",
    ),
    "52bda8b99b01de00a7a3a9600f1ac2a0881045d2fd1ef492bd230a56ce922694": (
        144000,
        "b6cf46f7a16b5f45ba5edbb214d5b995db15df0b19998d8227ddea834b9db865",
        "7f6f7ad588ac2ae7f6c83675d8f8d955d6c1fba4003056886b530cbabb26ea31",
    ),
    "ff2a7601ad144484a123f9e71be6a1e61840a06d7609107d5d86cba9c3da3238": (
        180096,
        "4301ec0d380039f28bb8df53d6f125b9a138d8f1ee20d1986c8981d600b1cd30",
        "4301ec0d380039f28bb8df53d6f125b9a138d8f1ee20d1986c8981d600b1cd30",
    ),
    "f37b3d4d00f0aa846b4087fbcd6018f13a586bdc3c0462ea51b640b31ffd29e1": (
        168960,
        "9220a7915e979e6074a604152ff25ec8e667d3670bbb47661f0c20f1f2032e5b",
        "ace2a21543df864db5f3036e7f8c3b17447bac5eadb86b3ad7471fafdc36ccb0",
    ),
    "ea8ff5d91e2d09a5d7ae4265837d06e1edb23351850c4af6749b9bb22ea8e696": (
        175680,
        "8ecfd9a5c0c613202494c45b7b24044fefa66df82d0e66c69f636d0f49938f85",
        "004f5f03b2075cf76a862282caff0843b0d5a8d4c42e89e529891ae9a8550584",
    ),
    "dd62c4152aaf9369701ebb69a0ca8a97c974b4ee327257b3533c2ff7b05136af": (
        48000,
        "dea64d3f94d6c433a8eecdd1f2734186943fdee34b210301c97d0369c60b51d3",
        "055a39320b178610bacf1a67c79c81591446e819a92c14835c673f396566bec5",
    ),
    "c1891e50e15a64549356dfa2b0aedce8108d8a322a3b6131c7d92e23535563dd": (
        192000,
        "55302d64bfa4b86ecca80e3fa824ffa2afe52b5babe0963f06bd10cc1b1e6861",
        "aea57836903dca372b00102a4e1ede67b1bfde34043dfd1a724433cb5356175a",
    ),
    "b8b3cfbf6201e067fb3b9d05a5507dd50fc3ed0026680979a6592fcd98c53444": (
        190272,
        "cf60bec6aee71b514fa71abf7546431c72405e7e2b4453151c05460702773be8",
        "e62d48a824d279e8c14bf343809af0f46d9d5f8fa3c3fa02283fb1482978270c",
    ),
    "934e9abe27d5bfb0d0c2f595500829fadcde0a361926ca1be3045bef475cbe58": (
        155136,
        "3079cbe40eca6be7f5c45ef8a50a236f7349e08db55152ecbbb42ab20ec69d20",
        "51ba50080f538f96f614d36a905c42b129de8967e60bfe491113d7a56193e36c",
    ),
    "8e9edaa1ecda74c5d44fb5b027668ca4be721dc4a2621acf74f3f2c868781067": (
        188928,
        "f46efb27538d3d56d94068c501254abe3bbaac1825636e4bd0e239f552fc0a25",
        "ea23ede37fa22d05ffcca036d792ec40bf207df613e8e55244c40fd41a7b3e5d",
    ),
    "8b030b4989c721c5a42c9ba727dc1634b2967b13a835502f2916ab99675188ac": (
        1675008,
        "73184e57dce1ddc2d0a15331ce752e63658bba9c3ae79a8c4c591e912303aae6",
        "dd167804160231696ab09d808f3a5f384dd42e7fbb2559111bc6f40d355a9024",
    ),
    "8239028450e3b7422741b9003b348a57df8b692f6299492c4f90fee98858e315": (
        1382256,
        "4984d589e2aa3ffd3986d632b2d8711d04dd1d403550128e2a0dfbbe345a4005",
        "6ab6dae89104c3c63910641daa8a79c09428f8ce610c0e148b772f4158994cf7",
    ),
    "48b8dcba7ca01b5e4fe51ea386d8169eda94adbd9ca3a3b30a1270a23c05648c": (
        192000,
        "980e8fa44af826d3857be468d38b66674a477413f7a75643f08b88f00f449b3a",
        "738fd43ac6f015678c83e49b0a66bb45e5837e514020f882134efc2a231a41ce",
    ),
    "2270b0e77f9ed19b7c1ffe66210b5269e9930ead8147bfec74ed56db9d3a7ea0": (
        179904,
        "3f7a04bce10452439f367364296e4986403bd0d6db3d3b0d166cedd5f6230ef8",
        "3f7a04bce10452439f367364296e4986403bd0d6db3d3b0d166cedd5f6230ef8",
    ),
    "0bc177e54f88cc67ca664f04dfa261618d24973333c15d7d58ae31a90f19ae56": (
        155136,
        "dfcce03ab44f4567ca6e30632b840cae7c0df01b881da1635fdf476fd53f05ea",
        "dfcce03ab44f4567ca6e30632b840cae7c0df01b881da1635fdf476fd53f05ea",
    ),
    "e03bc698f6189a3eda3657ab7c18ea89462c329b41a89e5669e36e2bae33faed": (
        221952,
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
    ),
    "ee8eeb068b1b21f681bdf85db6cb4c955c986869e389f0c9d77e928731db481d": (
        2348688,
        "9ebb872a3abecb4333d4eb4bf52e0e55d1008f72e2e570e27503624d38ec2859",
        "2b6afea22cdba74299795a7ec4a7d0042439e870119e306d0e7a5dc07a6f428b",
    ),
    "c7fec86564e47d96b35192d56a7041cd4ee644fa75efb34556ccca977c3c7494": (
        3839568,
        "3677c982373b12467abcf8004a0f4b644488f8bcd52faa25c2f27940665a74df",
        "2efcf3fe8471ca0324e8db0e7a5aa9fffe680ff748ef34feeede2e499f2a8ff5",
    ),
    "a9f52d0ad7787cbba15def911e4580861b58906089cef938ed1bc8120eee587b": (
        1520496,
        "e6ae108b22ef37dc1d49869a21bb1f1e18eb9e1fc7aefc53495df7ca87978e03",
        "15e3e93d6165513ee3111decc1a84dce60355167bc18f9edb35625eebcca9e7a",
    ),
    "973ae576d6b210f11c9676309311514f4a1c60098bf800dc2da628f08392feb0": (
        2764464,
        "c956d835aee1a64b452da0b5bcbc441006d1274c03c0a16b0777d98c77424238",
        "18b394924db4d8deb6b0a9d79fc37e75b245bb399572f8161e32f69758995f81",
    ),
    "96c3d7612e6fad93af1fc014ebb54ab9fd8cae48b31a049d94ccb379f639b6fd": (
        4102560,
        "c55989d4103f7e1cfb38a0614271ea4e620c232b6425f16cbd9cc613059d3a27",
        "8e8c7b9a90b4d12381178db29d8bf975d60098afe27d73e0e45f4f8fe0225e83",
    ),
    "88bfededf6035c0947abc9537cced31265753ca0cfddb670f7d669dc7735b634": (
        2056656,
        "bf1858de0a03807b7a14d27660764806682d8aef7d3bb72136a3ae12e320576e",
        "3ddf975e310a53c8cc4c13eb67daf58f1a60bd432d5527b2bbb8e196adf594e7",
    ),
    "82c7047f11df83f1bbe3dc68c75acf9349115dc445962288966e7c2b79d42bc5": (
        1860480,
        "3d8dca7bdee59737109613fcb16bb25d4c3989faea6b71c250e20e6291db68d6",
        "24f3f7581843862e00c662f8338155fb40dee3516a57d8fbe492c56617586436",
    ),
    "7a80146387a1430e43382f2d43c24029a53a290b1a020fbd67cc7b3a951a79b3": (
        115776,
        "f1969d0a9a5d38a3e30d700a9efc8ca09621bb6c11f356de8928be29b11096ac",
        "35479411e0f848ccce9807a5078e12c085084a7c6fcce9c7e35ef8d5d814cc6d",
    ),
    "640314e15c0928ab8ebbe78de7548296894ac433fca1b9da6ae81e084d51c750": (
        1819200,
        "dfc924bfcf3c9559a636b1284cd7962736db4732f11ef78aadbfb160e8e99a5f",
        "f36bfce8626b311e8feec8465f65a1ff2b4284d392f444fb79a1532a18696a4c",
    ),
    "5d30c566246de83acf1967b1f1354ff683f2d1c30f5323af35c241cd62deba42": (
        2303760,
        "9e2fb2846bb9466df520d87e587e969eadb8e662848fe131b570072a45bd0327",
        "7138258b1683aaf89db6559c9b6f6915f78b6436b473af2b606a42455a0b0e0a",
    ),
    "36d077e741941f50a62705f3eee80d3ebf3205c4f60a55ee8aa99e10dcb61242": (
        2195472,
        "0b2bf3efbff72a26c91a285140d556819f84dab78c753fb0512369004aa523e5",
        "83627a177377885e583a5ed93d135c13fd7229545b6eef2f4a67c0228bb5146c",
    ),
    "3323fa312a5223ec42d851b320ae66e92d8db9611254f663fcbd37e39211b4ab": (
        2226960,
        "df309e38369f8bc81a823728acc891ee917219aded5f0cfa0040db07215a52d4",
        "2f75e1f03c155881c9d9fa7622cf8eaef25356ad405689f13eaeb697331fab30",
    ),
    "2c1b7333f6067a5178a89a77dd82fb176c5eab252f6d05b0957bd66f00a40650": (
        1049376,
        "74b1d694caa0b5939b96f62e526ec62981454aec1f39b5622e7c784d4d9b03bc",
        "404a64cf9a267a24a695c1c52d62ff16cbeb8c4081240eb643e1cbc4e6988f71",
    ),
    "0de1e368d80df4d0feccbe46e4b8e2189c19fbaf4425b8ac38ede8c347a10148": (
        2303760,
        "1424506d22c4e50869e8d7166e8357233a2fbecb336f05609a7faa917c8740df",
        "bf02ef2b8f8e579f77ea952b29c64205f1ee110c439bbba4c6f3a80951294eeb",
    ),
    "088b0effdbd24f098cc3d2b324c2e9b9acdedc30f5a5453502e481a5784f02f2": (
        1578048,
        "ba8475604fc0faa12ea30953df94b3ca9b69d8e378375a40decab24bef1b0f14",
        "ba8475604fc0faa12ea30953df94b3ca9b69d8e378375a40decab24bef1b0f14",
    ),
    "ec486b576d8e0ee13a4568db8aa996345ab4b757d16263813ca284dfa87e9b50": (
        3016368,
        "ec86f7fadfa922ecee40ad0c1f8d54e3d0a45d782aff64fdb50e662a485349c7",
        "9b652d15966a75c328f15401450c7c903160b88b0da55671db233ab55147652f",
    ),
    "cacd226dd0196d32c7d5f94775b99d680ecd30428cacd53241c48b79eec3a0ac": (
        936288,
        "e83ed9ef0937b38dff8683089a77ae93ef027a0f7903d3423ca37ed5c08a3a92",
        "e83ed9ef0937b38dff8683089a77ae93ef027a0f7903d3423ca37ed5c08a3a92",
    ),
    "ca41b5ff74cc00384c990468788113bbaa6d732f7afa43fd495e815434fb791c": (
        887904,
        "4c5b2640d6ea1a6d214be88362365a1435a5689b60e480100a7320a60c44fa7f",
        "ead360fc548697f2f1905a1018535eb8c35471bdb5c268964c2fd174d365e2af",
    ),
    "63017799b12d7490c0029618a89595c23d6a29fd62c7356a6799776af284e855": (
        1722240,
        "255ef914a962e64c441dba3271164c0546f9a0487b39670641d97edad85744fe",
        "7d85fb136d3ed6c5d7069d3d48b141efa503aec6dd4427f2bd5edb8093a1c02f",
    ),
    "4e972455e8499187c73400346cfd5bc4e7bee0807392e6a0739032d52b99787c": (
        4146720,
        "27e60530d2919940ec625f372873d3b069965efb0a74fee57cd68a092bd1aa6d",
        "38a865a0fef708da7fe2e2aca191bc57f854efaf8615a8176e5443ccce33dc16",
    ),
    "05225984aaa3620ff559826e830daf721133e1a5d2b5526698c88a44cb292545": (
        1529328,
        "7700a55b3cda2f66c8ae5361c6fbdcf4e035198d360f89dc11b5d57b4bd18237",
        "20ed963aed26c5076b7a1d340f4cfb73140cab3787133b45a741d5cf576430dd",
    ),
    "609875c400e83007f27ace6e9cc037b74ad3a97cc45f9dceebdfc8a01111c7c1": (
        28416,
        "2d188bd44694bc5f5711cecb33f79f25dbd84eb791cd753ffc5e1a09f6e42716",
        "2d188bd44694bc5f5711cecb33f79f25dbd84eb791cd753ffc5e1a09f6e42716",
    ),
    "e05b4e0a82063390bb431be7ab72f56e721422a8bd69f1079262a4f8a657b05e": (
        1171296,
        "32771a4712f87ce4361c45de6a835721513110a3f73e757d64eb9681ef7ee6a5",
        "cf14db06453275ab565eb99d14aae61d697e1ca6040468927fbc0f2b3dbbae99",
    ),
    "ceb1ef02e31b32c4d943497cb7868ffff3e76f0974c5edb3eb4e0ab2a96c77b1": (
        2441376,
        "06ed7c42ea573799231f81284b7635776291bb2e222eb6f29b180feffa5dc8c1",
        "41c44002c90a4ea24c1fbaae5a383b1e0608f339d1b5f6d912b9e107113be60a",
    ),
    "542ec70a016fd3821439a328a3110971af8786af4d58c248145ca41dde567cef": (
        2351760,
        "efcb7507fb33d8ff2ed4470de8c8b3317a685b970a91624e2c56a488c1a0efe8",
        "7afd30a21aa4fe1363a2f2388f387caf06c134cd668993fa0a364e25c7ce242e",
    ),
    "bf810fd76a2783d9879db5d040c9925d2c871dc86644c3b02be3f40bab11e37f": (
        1419120,
        "f0e6e63f1e367e6e1476ef392073d433dc65bdc56c136c92759f878966798e3e",
        "152d5581692cbce6d1a546a0881c565c4f310e5c5d2e76c08b26984326664ea7",
    ),
    "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc": (
        2383008,
        "b340991b34702dca0a93acc19118f39cd4d0710e95a895198d28fc0f39ab778b",
        "c3e054dad6d8b2178a5daffc9764b1a103f38deed96ed38b8ac2baca5b4dd4de",
    ),
    "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8": (
        2383008,
        "b2955ecc452ca86216bb82ff424fea34ad7cb15d355e4df11ba26ce2a654ae82",
        "b2498cd9688d5836189ab9ca86fc161529136f9e08d802c155b5be92e1ed0a1c",
    ),
    "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37": (
        2193744,
        "72152eb2b56ac00f7ce57b4aed2f8c8bbec5ea9223efc86031b69a0f8861daef",
        "87acb73ec099916ee4c44d750d73dc51b553f3a29bd293b6a73d00744a44190b",
    ),
    "98c3746158ff81fc9df332aa003c1eb83557301f2497194b67158eda05cbb995": (
        29376,
        "234dca974a9148f2846c93763b8bd6df13da2e9cc76e26c5f6f98492c74cba78",
        "234dca974a9148f2846c93763b8bd6df13da2e9cc76e26c5f6f98492c74cba78",
    ),
    "9aea3c4b28398638d2c19298fb42ad7be51a060daddecb3bc72532e57dc1f76b": (
        221952,
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
    ),
    "af1c76b840f0b974272a16cae663784f2d6467aa58e60d9e0fd8c50e7985ed85": (
        17088,
        "e64f5e5c1143e4920275d83725e112f4b2941956d95e378737ee96ef12897eeb",
        "e64f5e5c1143e4920275d83725e112f4b2941956d95e378737ee96ef12897eeb",
    ),
    "06423efe3a68ad99eb1507bfde7085fc6e293fc3711a20a1bfd32bd5bc1d57a6": (
        1486128,
        "f8abc4e3cafc1fe77421d4f6f99e5efcbb983eefc1dfe912a9da0075fb0a861d",
        "9f42a09aae502c8bee17168b55afd9022b99c4a5abc30226f8fe7336f71e13f5",
    ),
    "48fef720393e9b9c61dfe2d286862ae6a8c828de80d0cfc0a9fc04fa9f8d84dd": (
        2650272,
        "025939ff54bd49abaa2d4f42cf6e881e27ba82e9d170795b91fc5efb2180db5c",
        "98a4e5794fb433a6bf6bfa13713edd2b2ecfe68e842d16982ac0508881e388a7",
    ),
    "c0866040baaaaca2c0918191d6bf4c8f1408fe1556928101918fc01c31b354e8": (
        791904,
        "44942ec925d77efc7e8d4663ee8c016b42633f27eadf57eaad57923d6a355ae9",
        "c6d6468d16a7923a9b386e2e66695984132f7b144ae6fa6b691078538ad1ae38",
    ),
}


CNTI_PROBES = {
    "b65fcec81820a84ed2496216ac4ddcccb4e1405d4d425ddf4d449cef1103afd9": (
        "7736a485ce547d9c4ee5229c73ee15aaa48941c11d45c29b969fafb29da52902",
        112896, True,
        "b53d32c63f3c51d9414de9b8032ec5a9399c93e3201984fa66b48812dd27ce90",
        "b53d32c63f3c51d9414de9b8032ec5a9399c93e3201984fa66b48812dd27ce90",
    ),
    "bd60d8948251fcf86ce107fefe76c0a55062b7a9778e2b85f15bfb91b6bbac54": (
        "4f4c82bcfd76970bde2efa7dd0935349a11a062748358b90a03db661af4a56d4",
        96000, False,
        "6ca8a9d7d5544cd8e678317fa5cb08da7eb8e068171ab4701c3546ecff11fb03",
        "d03864b67c5c79d277600714441ebad4fd8a92182e3d8c1727a552dfc2e086d8",
    ),
}


def verify(renderer, score, normalize_cnti=False):
    data = score.read_bytes()
    key = hashlib.sha256(data).hexdigest()
    with tempfile.TemporaryDirectory() as folder:
        if normalize_cnti:
            # Separate diagnostic captures. The original loader rejected these files.
            digest, frames, full, expected_fm, expected_dry = CNTI_PROBES[key]
            copy = bytearray(data)
            copy[16] = 0
            crc = binascii.crc_hqx(copy[:-2], 65535) ^ 65535
            copy[-2:] = crc.to_bytes(2, "big")
            if hashlib.sha256(copy).hexdigest() != digest:
                raise ValueError("Unexpected diagnostic input")
            score = Path(folder) / "diagnostic.mmf"
            score.write_bytes(copy)
            print("CNTI-normalized diagnostic", end=" ")
        else:
            if key not in CAPTURES:
                raise ValueError(f"No reference for {key}")
            frames, expected_fm, expected_dry = CAPTURES[key]
            full = key in FULL_SCORES
        trace = Path(folder) / "trace.s32"
        subprocess.run(
            [renderer.resolve(), "--ma5-mix=x86", score, Path(folder) / "out.wav"],
            env=dict(os.environ, MA5_BUS_TRACE=str(trace)), check=True
        )
        with trace.open("rb") as fp:
            raw = fp.read(frames * 16)
        if len(raw) != frames * 16:
            raise ValueError("Short trace")
        if full and trace.stat().st_size != frames * 16:
            raise ValueError("Unexpected model tail")
        pairs = memoryview(raw).cast("Q")
        for lane, label, expected in ((0, "FM", expected_fm), (1, "dry", expected_dry)):
            if hashlib.sha256(pairs[lane::2].tobytes()).hexdigest() != expected:
                raise ValueError(f"{key[:8]} {label} bus mismatch")
        # The dry bus is now authenticated against the original x86 capture.
        with wave.open(str(Path(folder) / "out.wav"), "rb") as w:
            if w.getparams()[:4] != (2, 2, 48000, trace.stat().st_size // 16):
                raise ValueError("WAV format or length mismatch")
            pcm = w.readframes(frames)
            if len(pcm) != frames * 4:
                raise ValueError("Short WAV")
            if key in HOST_PCM:
                if not full or hashlib.sha256(pcm).hexdigest() != HOST_PCM[key]:
                    raise ValueError(f"{key[:8]} host PCM mismatch")
                print(f"{key[:8]} original host PCM matches {frames} frames", flush=True)
            for i, ((x,), (sample,)) in enumerate(zip(
                struct.iter_unpack("<i", pairs[1::2].tobytes()),
                struct.iter_unpack("<h", pcm),
            )):
                expected = (max(-32767, min(32767, x)) * 32767) >> 15
                if sample != expected:
                    raise ValueError(f"{key[:8]} PCM mismatch at frame {i // 2}, side {i % 2}")
        scope = "complete" if full else "prefix"
        print(f"{key[:8]} FM, dry and dry-derived PCM match over {frames} frames ({scope})", flush=True)
        return key, full, frames


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path, help="ma57render built with -DMA5_TRACE_BUSES")
    parser.add_argument("score", type=Path, nargs="*")
    parser.add_argument("--suite", type=Path, metavar="DIR",
                        help="Check every registered SHA.mmf in this directory")
    parser.add_argument("--priority", type=Path, metavar="RETRO_TONES",
                        help="Check named LG and Samsung originals by path and SHA-256")
    parser.add_argument("--normalize-cnti", action="store_true",
                        help="Run separate diagnostic copies of two rejected inputs")
    args = parser.parse_args()
    if sum(map(bool, (args.score, args.suite, args.priority))) != 1:
        parser.error("Supply individual scores, --suite DIR or --priority RETRO_TONES")
    if args.priority and args.normalize_cnti:
        parser.error("Priority checks require unmodified originals")
    scores = args.score
    if args.priority:
        scores = priority_scores(args.priority)
    if args.suite:
        registry = CNTI_PROBES if args.normalize_cnti else CAPTURES
        scores = [args.suite / (key + ".mmf") for key in registry]
    checked = {}
    for score in scores:
        key, full, frames = verify(args.renderer, score, args.normalize_cnti)
        if args.priority:
            name = score.relative_to(args.priority).as_posix()
            if not full or key != PRIORITY[name]:
                raise ValueError(f"Missing full-score verification for {name}")
            print(name, key, frames, flush=True)
        checked[key] = (full, frames)
    if args.suite and checked.keys() != registry.keys():
        raise SystemExit("Suite inputs do not match the registered hashes")
    print("CNTI diagnostics" if args.normalize_cnti else "Original scores")
    for scope, label in ((True, "complete"), (False, "prefix")):
        lengths = [n for full, n in checked.values() if full == scope]
        print(label, len(lengths), "inputs,", sum(lengths), "frames")
