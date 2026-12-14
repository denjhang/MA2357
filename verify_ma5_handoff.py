"""Check MA5 FM and dry buses against original x86 captures."""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


FULL_SCORES = {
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
    "e03bc698f6189a3eda3657ab7c18ea89462c329b41a89e5669e36e2bae33faed": (
        221952,
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
    ),
    "ee8eeb068b1b21f681bdf85db6cb4c955c986869e389f0c9d77e928731db481d": (
        96000,
        "351a8054b23144894668c6a51d5dbba82f56523ef43cc45b6f4d7060a969c31a",
        "cce0396a6625bda19daab83deaf9e2121ee52ddcf437c76ea95cc7c5cc5778a4",
    ),
    "c7fec86564e47d96b35192d56a7041cd4ee644fa75efb34556ccca977c3c7494": (
        96000,
        "e1990526c95529f501a98f70fe07ef70475e5ac607780a2218d28e8285f96cf7",
        "9215673a60911d908e76f032ca35661a1a1c52bd6ff8635930fceb60795e081a",
    ),
    "a9f52d0ad7787cbba15def911e4580861b58906089cef938ed1bc8120eee587b": (
        96000,
        "8432448dead0ea899c602555ea8d6e6199144ef095a8f6552f57d2eb3902700e",
        "9f46959fe8c159261949c4022f67a68ad816bd51ad9b86a9978b62f67d4a6dd1",
    ),
    "973ae576d6b210f11c9676309311514f4a1c60098bf800dc2da628f08392feb0": (
        96000,
        "aa4cdbf6fbf5de3066b2048480723c8344e004e2a5a719b2bdfc43a6639acf78",
        "4bdc538b56392c134f26fa4a4cec01ff4d26299cd35973dac28d6384a099c338",
    ),
    "96c3d7612e6fad93af1fc014ebb54ab9fd8cae48b31a049d94ccb379f639b6fd": (
        96000,
        "1f87fb393bc57b9e17fc6c607716ffa95d7ee51e3e4cb07983336bf581b71d21",
        "c572585af9a06db94869b329d5bd18848c98511f59fa08731a66696c32dd2386",
    ),
    "88bfededf6035c0947abc9537cced31265753ca0cfddb670f7d669dc7735b634": (
        96000,
        "3c74313f5a5a89ec60af13467821378e55f0f86bb224d4b5581c3a0ecf811e45",
        "8446f22c48bf52e20e7d853fce001c15fad1b30d7699238127dae2e9e9f120a0",
    ),
    "82c7047f11df83f1bbe3dc68c75acf9349115dc445962288966e7c2b79d42bc5": (
        96000,
        "351a8054b23144894668c6a51d5dbba82f56523ef43cc45b6f4d7060a969c31a",
        "0d5e6b6c144532436d998994404a9a3925f7b39785af08277ef41955a2e05941",
    ),
    "7a80146387a1430e43382f2d43c24029a53a290b1a020fbd67cc7b3a951a79b3": (
        96000,
        "351a8054b23144894668c6a51d5dbba82f56523ef43cc45b6f4d7060a969c31a",
        "fcbb080a2b6d9f8dd73a30fe0ab14251870d4e37595a45dd60f9bc0a3352875f",
    ),
    "640314e15c0928ab8ebbe78de7548296894ac433fca1b9da6ae81e084d51c750": (
        96000,
        "43aba9f5cd70f2c6b01c3a4fb350ff01c859190b82bce714e4f3a15b6d601bb6",
        "7d2fde8fbe37605a5cc0abb23fd4b6653ab915bc9699dd4605c9c0b159f73d02",
    ),
    "5d30c566246de83acf1967b1f1354ff683f2d1c30f5323af35c241cd62deba42": (
        96000,
        "5b0cd9a1941f78fab5bf61c57724aa31b83a39ae9f26825b8fd067b85d9daf0d",
        "5389fff776fdb1940dcb0b8cb74b922d325893427f21e0022518c2acd4ecfded",
    ),
    "36d077e741941f50a62705f3eee80d3ebf3205c4f60a55ee8aa99e10dcb61242": (
        96000,
        "8474f8bcfe6f59f77b566708ad58040da21a0dc9d133dd1d6fe0474b08bf45c6",
        "6b50336346207ca9d14b3c263323d4fc087822a3d4d5e6c1b5d3065fedb5bc16",
    ),
    "3323fa312a5223ec42d851b320ae66e92d8db9611254f663fcbd37e39211b4ab": (
        96000,
        "c104f811ee63c6d99e4507de13729c1cc4c2bc5ec9ab5e251d177d965c574910",
        "66362d3a8aa6c5ca99e9e089fa95464f5d6f2763f631e857aeba39e11693513a",
    ),
    "2c1b7333f6067a5178a89a77dd82fb176c5eab252f6d05b0957bd66f00a40650": (
        96000,
        "9199cadb1372708e338064e8d626b618a1c1001d526ed8e63aea47fd1ad0e29d",
        "6625babf6e929f2649f6ca97e8d560d00cb5df0a8de1cbfb526d26f2e2ee6f8e",
    ),
    "0de1e368d80df4d0feccbe46e4b8e2189c19fbaf4425b8ac38ede8c347a10148": (
        96000,
        "c38867d6aa50db75848e2c373b35473090e858bd469d91d0244bb6a01765dae6",
        "f702a60feb6d6c6768f6ea4bdac37dd797272209dabea9658657630bd0d44eb1",
    ),
    "088b0effdbd24f098cc3d2b324c2e9b9acdedc30f5a5453502e481a5784f02f2": (
        96000,
        "06d06efa4db93dd0c3665798aff0cc95a454ced2e3d6cbe8a9b1d8fb376c54e9",
        "06d06efa4db93dd0c3665798aff0cc95a454ced2e3d6cbe8a9b1d8fb376c54e9",
    ),
    "ec486b576d8e0ee13a4568db8aa996345ab4b757d16263813ca284dfa87e9b50": (
        96000,
        "aab4d76936d900279304a596294dbca6c94363a82096881271e917932e37993c",
        "4fed8b948630185074e79f98727c68e45fc13a8daa70bcf1408b3eb6f883b120",
    ),
    "cacd226dd0196d32c7d5f94775b99d680ecd30428cacd53241c48b79eec3a0ac": (
        96000,
        "39088cde6f47060cc088a3ddcfb5eb202b984b53a36fe2efc8c319e8ef497d37",
        "39088cde6f47060cc088a3ddcfb5eb202b984b53a36fe2efc8c319e8ef497d37",
    ),
    "ca41b5ff74cc00384c990468788113bbaa6d732f7afa43fd495e815434fb791c": (
        96000,
        "4584f6fe97cbfd103b0b9258114d9cb53757df79a16a178620b859091a6b0549",
        "b6e5bb63c6e19905adca7c747099729ed471627731676e777764c985df212cea",
    ),
    "63017799b12d7490c0029618a89595c23d6a29fd62c7356a6799776af284e855": (
        96000,
        "762acbff2d805b272d0a7d38f884c1894eee6548679e195fa22398d1ec4771ef",
        "45481c4fc3ded9a57b80afec7376b2f1c8d20c0aa703dbecb7de03f94d27cd63",
    ),
    "4e972455e8499187c73400346cfd5bc4e7bee0807392e6a0739032d52b99787c": (
        96000,
        "2e73a2e8a2ba9d71ef66be795202d3ec6ce388c2877fddd405e9d0a3580584ca",
        "2e73a2e8a2ba9d71ef66be795202d3ec6ce388c2877fddd405e9d0a3580584ca",
    ),
    "05225984aaa3620ff559826e830daf721133e1a5d2b5526698c88a44cb292545": (
        96000,
        "111685c5509dba840d8ebabdc0282f86975385b4fb9e90b235dc94f5892c0ee4",
        "59435ecc841d15100ace06dcaa39b795f9d8bbc6237f26ebcf760b13b347c305",
    ),
    "609875c400e83007f27ace6e9cc037b74ad3a97cc45f9dceebdfc8a01111c7c1": (
        28416,
        "2d188bd44694bc5f5711cecb33f79f25dbd84eb791cd753ffc5e1a09f6e42716",
        "2d188bd44694bc5f5711cecb33f79f25dbd84eb791cd753ffc5e1a09f6e42716",
    ),
    "e05b4e0a82063390bb431be7ab72f56e721422a8bd69f1079262a4f8a657b05e": (
        96000,
        "75c9150c94d661361fca80f80ccfc298d330b269393ab69703107410a1d04238",
        "c6aa93cc564e1bd0e30d853433ac18e8c98435a8c596cb86a7f83ab47f2eddc9",
    ),
    "ceb1ef02e31b32c4d943497cb7868ffff3e76f0974c5edb3eb4e0ab2a96c77b1": (
        96000,
        "bcc2eaccaf46ac5822b5f675b8ff8c884423849739492f420675e56979d30fdb",
        "4342f79f62205c31d428c28dd08540c0da97af1bfb059f5a036b81091703c3e6",
    ),
    "542ec70a016fd3821439a328a3110971af8786af4d58c248145ca41dde567cef": (
        96000,
        "a3a53b4b5465217b02108af79f32d05d010e620d6e7401b05d9473e71c4d8806",
        "ab18aa7d1238e5846d413f7b49432b17e08d4862529eb6fb579b4e15b1072336",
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
        96000,
        "15f80aa04ef806fef9f07b535afb4e3c77bf560e603c17f8ceaa9d534a915262",
        "72e26abd293f5343dad840167265f331bb36188948d57d9cf2e16fd5797f6ecf",
    ),
    "48fef720393e9b9c61dfe2d286862ae6a8c828de80d0cfc0a9fc04fa9f8d84dd": (
        96000,
        "3a9885ea2dfbe198be07dbbe356c78a90d2b59487998f208b9c6d5a93d754309",
        "d1c01095c094a42e267a3e572393479cfc14df694c4fd756ce715a9fe22a4495",
    ),
    "c0866040baaaaca2c0918191d6bf4c8f1408fe1556928101918fc01c31b354e8": (
        96000,
        "aa3bda3464e1a09be1de320df4031579e451a95a6a6550838bf5b6294bcbf7b8",
        "61c94ce4e78587e206fd1b8349aacd69e00399c189b73f399c06b537b2edc022",
    ),
}


def verify(renderer, score):
    key = hashlib.sha256(score.read_bytes()).hexdigest()
    if key not in CAPTURES:
        raise ValueError(f"No reference for {key}")
    frames, expected_fm, expected_dry = CAPTURES[key]
    with tempfile.TemporaryDirectory() as folder:
        trace = Path(folder) / "trace.s32"
        subprocess.run(
            [renderer.resolve(), "--ma5-mix=x86", score, Path(folder) / "out.wav"],
            env=dict(os.environ, MA5_BUS_TRACE=str(trace)), check=True
        )
        with trace.open("rb") as fp:
            raw = fp.read(frames * 16)
        if len(raw) != frames * 16:
            raise ValueError("Short trace")
        if key in FULL_SCORES and trace.stat().st_size != frames * 16:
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
            for i, ((x,), (sample,)) in enumerate(zip(
                struct.iter_unpack("<i", pairs[1::2].tobytes()),
                struct.iter_unpack("<h", pcm),
            )):
                expected = (max(-32767, min(32767, x)) * 32767) >> 15
                if sample != expected:
                    raise ValueError(f"{key[:8]} PCM mismatch at frame {i // 2}, side {i % 2}")
        print(f"{key[:8]} FM, dry and PCM match over {frames} frames", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path, help="ma57render built with -DMA5_TRACE_BUSES")
    parser.add_argument("score", type=Path, nargs="+")
    args = parser.parse_args()
    for score in args.score:
        verify(args.renderer, score)
