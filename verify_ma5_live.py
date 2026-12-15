"""Compare independent MA5 speech synthesis with a private capture."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import tempfile
import wave


# Input SHA-256 -> frame count and host PCM SHA-256, excluding capture padding.
BASELINES = {
    'a40a93a0c6d9731f31464fc3fe3e36d006b997a2a678f27fd38120885fc3a953':
        (6014832, 'c911b6ab91e0d95680fe02747ca26772d3898000d2c91bf33a061d9132251b9a'),
    '565cc9a6ccaac6531ec7d7b8bfbcfdbaa615175b137c387567cdf06c1006fc6f':
        (4943040, '2f0d2ae30354cb62345fbc9047874e1046438278d2206847835ef494a5e6a21c'),
    '880fb2743fd4dc3f88b80eb6b11183037e2e7a83ddd53719e38e2e3d617576ed':
        (4031520, 'ab507d12cf66edea4245197dc80aa8eb7698b046ef0b7d42c92883fb685d304d'),
    'fca5236cd8f13cf53595fed733d4baf48d302c25f6088792b19cce287e0a3747':
        (3845136, 'a3ac3cc72e1b834eef071adb6c67d90089119f04a08cac88d0db894b5520b493'),
    'd7d96988fd35fe93ca894c63b88c4d9b0be2a772739677609b4eae4858d439bc':
        (3839568, 'aee794bfd463fc3778e0111661a6c9b6757aa58543fceea2556e499da962ec89'),
    '8aa5c2e069cce3fe9a96638dcf78085724b92218154373610d4a9fa153dc9a94':
        (3762768, 'f5e09347a4a4b9bf98166d579022efce280ee7796270c5864b0f7d139fac6fee'),
    '932114cdef6fb1a1bc11c64d7d1e629a6fd4751ded63b862855f276a58d677e7':
        (433104, 'ae807bcf691af537e1945b086d2805aab5f86bb5451f8ee450452916402c47f0'),
    '1220073d0baecb217a711d9a6fbbc6c6303c7ebab3221f2c87241f0c087af9c7':
        (433104, '1e01d30b1e6cb2070119e4cc78a2e7184fad13e80a3bab66c021b4da105c137c'),
    'd116b9413779953d742a752a95fc784fd3e25505c2495214a8d9a5b73ba569a6':
        (433104, '023acde20a8aa8d380bc411ef98ebbfb1360a76722157be524c033f6b8e150c1'),
    '7ef08e10f62b617f56abce0427d8f06b025f62db80ef96bf3f45cd52e920ab53':
        (433104, 'bcd1357f91515732b2f9adbc2d9009a6ea8fee6094eec82e0f7a10cd614d7386'),
    '608fdcdb305539770a9703e7c79f3fcc7523c540993512651db06c7c5539841a':
        (1535856, '7b1bbdd9fcac18587cdae32ff0de12954647a3c8136c524c79d77c7207f3dc28'),
    'cfae0521b87ecba9b496d751f6877d762747d16a4b6028ab7095348ca5b6756b':
        (3797328, 'dbbb7f57f303f8b1d2172834a2b7c7b05ac7c9ccfa55df4c5118f06460b68658'),
    'dcc5e733e5b73d604012311ec45f8737eaff26a3182980b86be579d92f3a38f2':
        (440784, '7547ebc51b7ff0c67aaeef28c96adc2895303cb90077b87dade9116279f0534b'),
    '36a766f2d2e075d647237a5992c1a8d055f1cb503faf0510f85a39bffe866ba9':
        (433104, '3dff3e86fe2d731ef2301c4d5d8065ad824d1ba474840a322bd3772b22a5fba3'),
    '82c5aba4908901b971db103608606e8c1e917c6fe652a284a54f69989fceec2c':
        (433104, '732f62203c9948efc18907bc6334274dfc8d743f8f06643271373968baa60b11'),
    '544728414ccac035d1aae496eaa61258f282e6195dc9118b17e928ee460be2a7':
        (433104, '900a08ad794fc722f4ede0049cfd85055676d0ba8db9ee2829a08e1930d18d40'),
    '4ce52f2701a215303e154581d5d39672679b8db1a2ee8d2d0a1a6412ac12ce45':
        (1151904, 'c41ba2dfc5496facbb32842602851763a0bab0f2c465c93c72fd2ffb7f4eafc3'),
    'aa72d47ec388995e7f3a0c2cb7762e8b5971e854a2f24c0f753973c603ca5b3a':
        (983904, 'aa06e6302eda9cc19a0766fd472c2c2a0c27f4c1eb69e4bc66198a19588820a1'),
    '341da97de7f3c6e728ba669d2516530e8ad2d55995d4038d5eb6838138a698af':
        (1385712, '94f57d87b1e8641e2bb535b9bed073246a28e28fcad955ebf9fef1cda113a646'),
    '43bcc40dc3f9961b51ae5193cc76b221ecd3d205966b3e6cd22bcd8d681ef5a0':
        (3185472, '4ffae30fcda147c188b8d81aa40d8e60f49396fb8b564973cdacb168c19dbf8b'),
    'b8f8f14f7488b13d35a92804f64dbdad86482bbbd3e5aaedccd6a469e5962aab':
        (433104, '7dcc75f967aa5c1ca6679a67b61da0d1f1f3481d3ca1b6b49b45e33469d19f2d'),
    'c1c6eba3a8992a8e9b6700757f75ad79c3ae7064b5ec2f880af4645c56f8aad3':
        (433104, '2cc34ba4f4017ca88e4141e3981eef1d58e7f1a8f8ff5a233e0c23a18945c568'),
    'd65e0451dcf00625c0215a233a8bd139ffa8bfaa6a47f0476e12d5090ddbe4d6':
        (433104, '460cf122d4a5716d4b57d9d9f6fb32a27807b4b58ed7acbadd27253d8019035d'),
    '7987de38215e730bd962fcdd2217ad9de819c41234609c5f9126444c1b906269':
        (433104, '393c8c5718d0ca500d9ba831def985dcc1f225186c4d62b1e32b7ed61dc51bfa'),
    '68ba019d906edaab09af2ee0d6b9adb63526326a24ea129957845bdf916dd4f7':
        (3046320, 'a762e5a25e0a509458e32786337b912e212f7c425f5b870c9301a3e652b2424c'),
    '9e67132708ed02dddce8b9523dba94a7944e94095ac9fc71a5ebf87c1f7547d1':
        (2855088, '94df80f5843ef4b81bc20db0ef568bca2e02842c2aba8e9e3f96ced415a133f5'),
    '495133ffb115749847f55027c2bc0a6d821e4a23a201896156b42213e9992f50':
        (2519712, 'a336b8aca0501001f7a61190d933f6d70a668058610095847307f0ddb8f5ef28'),
    'd2a01fb55b7b72e41e3a31c5f753bd69c6a19564d2d2b12782e3eea6ba227bdd':
        (2396448, '7ed33b1d0ead40438098bff4936e8803c26339ff2add470000e5d1420afc9c53'),
    '675c5298c5186be5af09c1dd7fce67099c4e4467961d6a412c6d2a9fbda77e48':
        (2303760, '04664b8fde8b5dfe0cea5994baf67043e968e0903fce069f8133b59d27a0bc2f'),
    'caa7f3eac06565b9595b790e50ac47264a23e5415bbfc976be02243be24a5093':
        (1230192, 'ef41da8589b5a6358e0ce8d8c5921f4aef33b09d4d704aa3228a3f9dd41596e8'),
    'd5ab1dac66a6e184ee4afd23cb80f444606655e8f830751285ccb845c4bb2084':
        (1076832, '3d529fc9f2fe7c1e9eb0d68de8f8a03e9dbab2ed8cf381b8eb7ad53637914120'),
    '3a439b64905e2967c96323844b21dfb558e5bac7f1b58f3df6c82cd2903ea62d':
        (1270896, 'aa24d1f50fd3d648eb98ab7bfa42850f90bcc2c6e70f19bc96840f93c3d8abf4'),
    'c92f7906862916e4f29cc098ff9954a0992da9327a72c9cce742db022f860eac':
        (1164960, '52dc70e0dc7ae5ff276efec8cf3df5534c1bddca2d636c38165e244e18d1f8a6'),
    '126c77ea0a1c630a83eaa02fc63d850df02f3553bbd580214fcf18580eef85a4':
        (1343856, 'f3ab6bf75fd551dba439e81dbcdd27fcd23b4b6819efe898bc9128d935ce3acf'),
    '25fd153ac7ee4dedba5519de5233260e26691a5231db47ec48a6a9fa1b3813f9':
        (3893712, '406d6ec90651ef0e6d1a99f010029fc15d809398724153083066a7b32be7e473'),
    '64ba2ba65282cc3096586143a3a5fcd7c6af276b2b7f7bc10ea040645da71050':
        (1036704, '9d43f2ca59235417b155c0e2c8dcd2678059aa4d7834def2076867fe880815c4'),
}


def pcm(path):
    with wave.open(str(path), 'rb') as w:
        if (w.getframerate(), w.getnchannels(), w.getsampwidth()) != (48000, 2, 2):
            raise ValueError(f'{path}: expected stereo PCM16 at 48 kHz')
        data = w.readframes(w.getnframes())
        if not data or len(data) != 4 * w.getnframes():
            raise ValueError(f'{path}: empty or truncated audio')
        return data


def verify(renderer, banks, directory, prefix):
    env = dict(os.environ, MA5_HV_BANKS=str(banks.resolve()))
    env.pop('MA5_HV_COMMANDS', None)
    env.pop('MA5_BUS_TRACE', None)
    with tempfile.TemporaryDirectory() as tmp:
        dest = Path(tmp) / 'live.wav'
        subprocess.run([renderer.resolve(), '--ma5-mix=x86',
                        directory / 'input.mmf', dest], env=env, check=True)
        model = pcm(dest)
    post = (directory / 'post.s16').read_bytes()
    host = pcm(directory / 'ma5u_test.wav')
    if len(post) != len(host):
        raise ValueError('host and mixer capture lengths differ')
    size = len(host) if prefix else len(model)
    if min(len(host), len(model)) < size:
        raise ValueError('capture or model shorter than requested comparison')
    baseline = BASELINES.get(sha256((directory / 'input.mmf').read_bytes()).hexdigest())
    if baseline and not prefix:
        if (size // 4, sha256(host[:size]).hexdigest()) != baseline:
            raise AssertionError('model length or captured host PCM changed')
    for label, expected in [('mixer', post), ('host', host)]:
        if not prefix and any(expected[size:]):
            raise AssertionError(f'{directory}: {label} has audio beyond model end at {size//4}')
        if model[:size] != expected[:size]:
            first = next(i for i in range(size) if model[i] != expected[i])
            raise AssertionError(f'{directory}: {label} differs at frame {first//4}')
    print(directory, 'prefix' if prefix else 'whole model', size//4,
          'frames match mixer and host, model frames', len(model)//4)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('renderer', type=Path)
    parser.add_argument('banks', type=Path)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--prefix', action='store_true',
                        help='compare only the captured prefix of a longer score')
    args = parser.parse_args()
    verify(args.renderer, args.banks, args.directory, args.prefix)
