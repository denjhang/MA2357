"""Build the versioned MA5 C11 player. Keep legacy reference binaries intact."""
import argparse,hashlib,os,re,subprocess,tempfile
from pathlib import Path
N=Path(__file__).resolve().parent
SRC='6c7d278b7d120cb6ded1dca4f2cea4fb1e7ab65cf71b4746daced01e5116d9ff'
HPS='2f40ab98e6ca448bca7bf85aafdca050e4360419bf968b62dc1db2ac7df94eda'
LUT='7bdccc72ed982d5f8b6b6fe397b50a3744ecbb4c3be691bde6beb68fe2faad85'
CLI=N/('ma5library_g623.exe' if os.name=='nt' else 'ma5library_g623')
MOBILE=N/('ma5library_g625.exe' if os.name=='nt' else 'ma5library_g625')
ATR=N/('ma5library_g633.exe' if os.name=='nt' else 'ma5library_g633')
SLOTS=N/('ma5library_g639.exe' if os.name=='nt' else 'ma5library_g639')
DENSE=N/('ma5library_g641.exe' if os.name=='nt' else 'ma5library_g641')
NUMBERED=N/('ma5library_g644.exe' if os.name=='nt' else 'ma5library_g644')
HANDY=N/('ma5library_g652.exe' if os.name=='nt' else 'ma5library_g652')
HPS_COMBINED=N/('ma5library_g663.exe' if os.name=='nt' else 'ma5library_g663')
MULTI=N/('ma5library_g669.exe' if os.name=='nt' else 'ma5library_g669')
GATE=N/('ma5library_g673.exe' if os.name=='nt' else 'ma5library_g673')
VOICES=N/('ma5library_g681.exe' if os.name=='nt' else 'ma5library_g681')
MIXED=N/('ma5library_g690.exe' if os.name=='nt' else 'ma5library_g690')
RANGE=N/('ma5library_g697.exe' if os.name=='nt' else 'ma5library_g697')
LINKED=N/('ma5library_g704.exe' if os.name=='nt' else 'ma5library_g704')
SETUP=N/('ma5library_g712.exe' if os.name=='nt' else 'ma5library_g712')
TAIL=N/('ma5library_g719.exe' if os.name=='nt' else 'ma5library_g719')
BANK=N/('ma5library_g721.exe' if os.name=='nt' else 'ma5library_g721')
TIMING=N/('ma5library_g731.exe' if os.name=='nt' else 'ma5library_g731')
INITIAL=N/('ma5library_g741.exe' if os.name=='nt' else 'ma5library_g741')
PREROLL=N/('ma5library_g755.exe' if os.name=='nt' else 'ma5library_g755')
REGISTER=N/('ma5library_g768.exe' if os.name=='nt' else 'ma5library_g768')
CUT=N/('ma5library_g774.exe' if os.name=='nt' else 'ma5library_g774')
PAIR=N/('ma5library_g785.exe' if os.name=='nt' else 'ma5library_g785')
CLIPS=N/('ma5library_g788.exe' if os.name=='nt' else 'ma5library_g788')
GATE795=CLIPS.with_name(CLIPS.name.replace('788','795'))
MOD801=CLIPS.with_name(CLIPS.name.replace('788','801'))
CENTER809=CLIPS.with_name(CLIPS.name.replace('788','809'))
CUE820=CLIPS.with_name(CLIPS.name.replace('788','820'))
TIMED824=CLIPS.with_name(CLIPS.name.replace('788','824'))
BANK831=CLIPS.with_name(CLIPS.name.replace('788','831'))
STOP832=CLIPS.with_name(CLIPS.name.replace('788','832'))
RELEASE835=CLIPS.with_name(CLIPS.name.replace('788','835'))
SINGLE844=CLIPS.with_name(CLIPS.name.replace('788','844'))
COMBINED857=CLIPS.with_name(CLIPS.name.replace('788','857'))
MISSING861=CLIPS.with_name(CLIPS.name.replace('788','861'))
TRACKING870=CLIPS.with_name(CLIPS.name.replace('788','870'))
COMBINED871=CLIPS.with_name(CLIPS.name.replace('788','871'))
DUAL875=CLIPS.with_name(CLIPS.name.replace('788','875'))
COMBINED878=CLIPS.with_name(CLIPS.name.replace('788','878'))
MOBILE879=CLIPS.with_name(CLIPS.name.replace('788','879'))
ATR881=CLIPS.with_name(CLIPS.name.replace('788','881'))
COMBINED883=CLIPS.with_name(CLIPS.name.replace('788','883'))
CHOKE891=CLIPS.with_name(CLIPS.name.replace('788','891'))
KIT893=CLIPS.with_name(CLIPS.name.replace('788','893'))
SCORE894=CLIPS.with_name(CLIPS.name.replace('788','894'))
KIT897=CLIPS.with_name(CLIPS.name.replace('788','897'))
COMBINED907=CLIPS.with_name(CLIPS.name.replace('788','907'))
FIFO918=CLIPS.with_name(CLIPS.name.replace('788','918'))
WINDOW921=CLIPS.with_name(CLIPS.name.replace('788','921'))
COMBINED922=CLIPS.with_name(CLIPS.name.replace('788','922'))
COMBINED933=CLIPS.with_name(CLIPS.name.replace('788','933'))
MOBILE936=CLIPS.with_name(CLIPS.name.replace('788','936'))
LATCH937=CLIPS.with_name(CLIPS.name.replace('788','937'))
WAVE941=CLIPS.with_name(CLIPS.name.replace('788','941'))
REVISIONS={623:CLI,625:MOBILE,633:ATR,639:SLOTS,641:DENSE,644:NUMBERED,652:HANDY,663:HPS_COMBINED,669:MULTI,673:GATE,681:VOICES,690:MIXED,697:RANGE,704:LINKED,712:SETUP,719:TAIL,721:BANK,731:TIMING,741:INITIAL,755:PREROLL,768:REGISTER,774:CUT,785:PAIR,788:CLIPS,795:GATE795,801:MOD801,809:CENTER809,820:CUE820,824:TIMED824,831:BANK831,832:STOP832,835:RELEASE835,844:SINGLE844}
ATR_SOURCE='4cf1846f6eb18ab939616921530634df9c7a69422886ef5ec230c9c08e6c55c6'
PATCH=N/'ma5_library623.patch'
REVISIONS.update({857:COMBINED857,861:MISSING861,870:TRACKING870,871:COMBINED871,875:DUAL875,878:COMBINED878,879:MOBILE879,881:ATR881,883:COMBINED883})
REVISIONS[891]=CHOKE891
REVISIONS[893]=KIT893
REVISIONS[894]=SCORE894
REVISIONS[897]=KIT897
REVISIONS[907]=COMBINED907
REVISIONS[918]=FIFO918
REVISIONS[921]=WINDOW921
REVISIONS[922]=COMBINED922
REVISIONS[933]=COMBINED933
REVISIONS[936]=MOBILE936
REVISIONS[937]=LATCH937
REVISIONS[941]=WAVE941
PRO951=CLIPS.with_name(CLIPS.name.replace('788','951'))
REVISIONS[951]=PRO951
JOINT953=CLIPS.with_name(CLIPS.name.replace('788','953'))
REVISIONS[953]=JOINT953
STEREO955=CLIPS.with_name(CLIPS.name.replace('788','955'))
REVISIONS[955]=STEREO955
JOINT965=CLIPS.with_name(CLIPS.name.replace('788','965'))
REVISIONS[965]=JOINT965
JOINT979=CLIPS.with_name(CLIPS.name.replace('788','979'))
REVISIONS[979]=JOINT979
JOINT982=CLIPS.with_name(CLIPS.name.replace('788','982'))
REVISIONS[982]=JOINT982
JOINT993=CLIPS.with_name(CLIPS.name.replace('788','993'))
REVISIONS[993]=JOINT993
JOINT1016=CLIPS.with_name(CLIPS.name.replace('788','1016'))
REVISIONS[1016]=JOINT1016
JOINT1021=CLIPS.with_name(CLIPS.name.replace('788','1021'))
REVISIONS[1021]=JOINT1021
def digest(b):
    return hashlib.sha256(b).hexdigest()
def checked(path,expected):
    raw=path.read_bytes()
    if digest(raw)!=expected:raise ValueError('Check source revision '+path.name)
    return raw.decode('utf8')
def stage(d,revision=623):
    if revision not in REVISIONS:raise ValueError('Unknown revision')
    src=checked(N/'ma57render.c',SRC)
    hps=checked(N/'hps.c',HPS)
    reader=hps[hps.index('static u32 be('):hps.index('static int var(')]
    reader+=hps[hps.index('/* Compressed Mobile Standard Mtsq:'):hps.index('static int compressed_score(')]
    (d/'ma5_hps_bits.h').write_bytes(reader.encode())
    path=d/'ma57render.c'
    path.write_bytes(src.encode())
    subprocess.run(['git','-c','core.autocrlf=false','apply',PATCH],cwd=d,check=True)
    if revision>=625:
        subprocess.run(['git','-c','core.autocrlf=false','apply',N/'ma5_mobile625.patch'],cwd=d,check=True)
    if revision>=633:
        subprocess.run(['git','-c','core.autocrlf=false','apply',N/'ma5_atr633.patch'],cwd=d,check=True)
    if revision>=639:
        (d/'ma5_atr.c').write_bytes(checked(N/'ma5_atr.c',ATR_SOURCE).encode())
        subprocess.run(['git','-c','core.autocrlf=false','apply',N/'ma5_slot639.patch'],cwd=d,check=True)
    if revision>=641:
        subprocess.run(['git','-c','core.autocrlf=false','apply',N/'ma5_dense641.patch'],cwd=d,check=True)
    if revision>=644:
        header=checked(N/'ma5_hps635.h','66e9187d844f855c0871d237c49310f71a9bc05058fda6d2ca1cc1053c8bdd70')
        (d/'ma5_hps635.h').write_bytes(header.encode())
        subprocess.run(['git','-c','core.autocrlf=false','apply',N/'ma5_hps635.patch'],cwd=d,check=True)
    if revision>=652:
        legacy=hps[hps.index('static void unpack_legacy('):hps.index('static int exclusive(')]
        (d/'ma5_unpack652.h').write_bytes(legacy.replace('u8','uint8_t').encode())
        for name,pin in (('ma5_hps648.patch','7af7a159f8aaaad6a2705c87533f5cfa816a6524a1b7a3514dd4187c5c34a0fc'),
                         ('ma5_hps652.patch','18d748e85e2bdb2ab056aa8fd52040829e68eab89584711ed3110ed0baab731d')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=663:
        for name,pin in (('ma5_mtr661.patch','7ff7987bb2be7817fa7b6b8ef17e141a5c223ddcfbacdfa3f1572b836f4e6a84'),
                         ('ma5_hps663.patch','3e419f906771c58c997a1dde1687c6ebb0d782b023cdeb9afbacbe2992d7bb48')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=669:
        header=checked(N/'ma5_multi668.h','b0398807499bee6c700b098935580d7a903756a26529e88ea2bda002f017e799')
        (d/'ma5_multi668.h').write_bytes(header.encode())
        for name,pin in (('ma5_hps667.patch','b0077379c3caad94ec1d2abf20f475a5f64c9a8810b902e7c8acf97560bd2733'),
                         ('ma5_multi668.patch','1046e9906ab842ae4496032b776c2687d6ade8c2d49d154f2326558c4975c312'),
                         ('ma5_gap666.patch','b70fc60d505014ca8e4793da52e94f2935821df15f3f2f5094dc1bfdfc7ec414')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=673:
        patch=N/'ma5_gate672.patch'
        checked(patch,'2fa18175f21acf6eba84a874b08c657ddba97f78733df3fa61747baf8c141a70')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=681:
        for name,pin in (('ma5_off674.patch','d30fe345048192d1c845f95bdd754fa63119c871d204daa5ab1fa79a48ef6595'),
                         ('ma5_gap676.patch','c90948b637c97f10bc29d293d4dc30f80e13c0043daf85ee56021093294792ad'),
                         ('ma5_kit679.patch','1404959687c8845cb05f0c77e1800f4b064d026ba0c24f9b121fb033e13f27eb'),
                         ('ma5_gain680.patch','fd91b86f49d60e353c98b575ed95b2fdd451d71bded34098fa4b6b1e8788ba19')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=690:
        for name,pin in (('ma5_hat684.patch','6b81874ae32c1c7ab7fef63e9e6878a06bcbb389df9f3e653203ab7d4b928ee9'),
                         ('ma5_hps685.patch','eb3b94d6abb0ed953dc01028b2ec7cf71d0374959309dd7535ba7f791c7dbcc6'),
                         ('ma5_drum687.patch','353e2fe495e543568fc51c6ba7448a67300072d7abfcb5b4cd8e0409446fc98f'),
                         ('ma5_fill688.patch','75c6322c5fc9c8191c75fa18cc621549e0dca646947647619ea0f81e165ad781')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=697:
        multi='ma5_multi668.h'
        (d/multi).write_bytes(checked(N/multi,'b0398807499bee6c700b098935580d7a903756a26529e88ea2bda002f017e799').encode())
        for name,pin in (('ma5_mstr689.patch','f7dd22c59f173221adbe18c9035544ae717d221c5c4d53451d59c4aff6b031fc'),
                         ('ma5_irq693.patch','72f78ad61bd36e430c5776576c6510e18dde3e5448021898938f273b53ba1593'),
                         ('ma5_zero694.patch','fbfc56ee195f65a795e55b5c97deec000ae47347ceaf3ba3ff84be0b5c5eff6e'),
                         ('ma5_multi695.patch','47b3626e679662712ed5e5f05d51ecd0330be37ceebd8b11ad9b4413bef1edc0')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
        checked(d/multi,'4bfb999b3d479b49ec03ee3814a3284d1f8b0c780d37fa3e3b408bf85cc775da')
    if revision>=704:
        for name,pin in (('ma5_idle700.patch','9375c6b51d3b6dc1914b52c988f3b782c59abafbddada37f23a729cac49b57b7'),
                         ('ma5_suffix701.patch','2407118e64ada84b4605dac382e67d7119d7f408da8da9563c4977879133489b'),
                         ('ma5_relink702.patch','f5410bb6afbe357c407447abae89aac3f6098bce39585dc9a293cbfc0744075e')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=712:
        for name,pin in (('ma5_short707.patch','7e563d83e916db31bf635d1cf23b61139a8a99cdfde416ce506216e7249546d4'),
                         ('ma5_tracks708.patch','161c36060718365be95cdcbd1486271777b55dac2ad1c14f9273051cb529962e')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
        checked(path,'6cbd7cf6fd45d2ccb4c0059ea631ae1dbe6d9325602bdc8910d9b6fcf75bd7dc')
    if revision>=719:
        patch=N/'ma5_tail716.patch'
        checked(patch,'b20b705ae4cf924100445d47c5c5d1dc62c15f9414d4d8a695e375dda514479c')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'8ddc94b18712ebc75add3fbabe9d80ef87f579ba99cc0214490141c6bd8e2bb6')
    if revision>=721:
        patch=N/'ma5_bank720.patch'
        checked(patch,'4bbe7a10f492cc23c6bf722c882e52fce6dd8ab4a3e94a455c814194991a6832')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=731:
        sched=d/'ma5_schedule725.h'
        sched.write_bytes((N/'ma5_schedule.c').read_bytes().replace(b'\r\n',b'\n'))
        checked(sched,'65dcf9fd3738b4a4028a60b71b5306b2110430919ee95f9c653fa208e3038072')
        for name,pin in (('ma5_fm724.patch','02ed15c732ce2ecc44be781ce7d36677a6a77a43d0115649ed12d50ea228c26f'),
                         ('ma5_tail725.patch','82c603bc40498f20f543f238ec157678fc4a2d4a5d44ef7e06a97f3d938783fb'),
                         ('ma5_wt727.patch','4e77c70fd933a911715d058bc0b05258f7ac36807963eef44b131e1465eb5203'),
                         ('ma5_master728.patch','5cbe4972ae18e93c1020f290ac138a8e0353abfde9d51028cb58a01c66b2c36e')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
        checked(sched,'7ce328a0cdb120d34a967a644aedb4ebc6463297f217562dc852971b3f36d746')
    if revision>=741:
        for name,pin in (('ma5_short734.patch','1c4c05a88d8f79a9fe9807f55e23a05dbbe889aa937f220a945bb13633a7a5c9'),
                         ('ma5_initial738.patch','5094cc4bf4d8def7a951070a1e2266a8ec69e7778222ef724ffda04ca58eebb2'),
                         ('ma5_window735.patch','53c8e3f38f77f8a357dd5cdf5b9256dbfcd373d971b8bc35ee5c677d682b9139'),
                         ('ma5_mixed737.patch','d39ceb731776669c712c86938750558b43c459b43bd6caab2d075e1aff29b77c'),
                         ('ma5_parse740.patch','0c89d0ee97512d73d61fe312e5fddd1250bcde1681b0c1c3062afb470a0c950a')):
            checked(N/name,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',N/name],cwd=d,check=True)
    if revision>=755:
        patch=N/'ma5_preroll755.patch'
        checked(patch,'64976fc53fe7eb234f54bab7a6c5bf615fb9669d56d6a4df74ec0a12eb0f29ca')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=768:
        patch=N/'ma5_register768.patch'
        checked(patch,'01eca5962b1fd855a67bd5d83d6019d71d0fdbad9bbc4f8135103b9d04de4401')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','38074ae26fa8a3d17150ed6ecf744af7e3d684b8be7ff70e75e630c7e7e2a277')
    if revision>=774:
        patch=N/'ma5_cut774.patch'
        checked(patch,'87e9c48470909a085ac237288f9998cca0444498d58eac0645c24f7d89ea1027')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','206908cae331b4c3c5f583e930900f599f881554040fe047752ceac6330fe745')
    if revision>=785:
        patch=N/'ma5_pair785.patch'
        checked(patch,'5f58f1353d8a5d8048a3f41e01b88eedccf065e9144a2b5fa6503a5d41d5a135')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','6fbf3f5b251e4356bd79b8961a1733de567ee1d301ec3c7f9d24f65a3655d4a7')
    if revision>=788:
        patch=N/'ma5_clips788.patch'
        checked(patch,'127e27952aab6fecf1cf5cb883cc8ab2a55c10aa7c238c025e88cdb50a366d05')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','75cdbec2b39de6db4e843fc1d0fedc6853a7e9ac6c1426a1405524300d067fd5')
        checked(d/'ma5_atr.c','2d62260195d8ebb6d6c07e8a41c0753017cc75ada48d4fe32cc7c8c2cc12fa39')
        checked(path,'9b0b6a6bfdfead2d90b14a91f7f91b01e1778f552c3351cc28261e32c0f1df32')
    if revision>=795:
        patch=N/'ma5_gate795.patch'
        checked(patch,'cb46eb3f4a4e44073bc15bcf82a4b6865c466cd0f179b1e06e49046ff0f827b1')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','23da9a061c64808d598d6fd7bd7fae1c512969630dd7465bdcae862d80d8bab4')
    if revision>=801:
        patch=N/'ma5_mod801.patch'
        checked(patch,'d451c9c332cd571e6ab011f5549977e70ec8771878c17683395bb30f6942f903')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','bd3e7d44bf50ea01ddf262f3b6a5d80ae3c0108bee1c212b905d95d8fa086954')
    if revision>=809:
        patch=N/'ma5_center809.patch'
        checked(patch,'b6376d82ca198e77016433b1fb53fd867614c2f8599c1649630b99bf774a6f00')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','8e00a268e9e1a01ae9be2275f7cab25a83c04ce4755aaa3984ce3d211d56ec8c')
        checked(d/'ma57render.c','f890c150081e6c0b9714f9dedc01f662946d062c99fbb034cec97d21c4654a90')
    if revision>=820:
        patch=N/'ma5_mspi820.patch'
        checked(patch,'bca9d2356a78f0105fba0700db69405af1ae7c620430c1d8fcce3649298610c4')
        source=checked(N/'ma5_mspi.c','a6de7c872997992ac905ea67a9a20da19784465f7f93151fa80c925202466085')
        (d/'ma5_mspi.c').write_bytes(source.encode())
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_mspi.c','b263b4480d8f3c67498ff85c59292625e42ec9d151f507f1a14cae6741a4f622')
    if revision>=824:
        patch=N/'ma5_timed824.patch'
        checked(patch,'39f2703a94d8adc103f23609db23ee53f25aadbd0b499b0fe1ed5689fc2a3418')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','89509575e8bbe4fcfb50b3a45ed3332325e8faafddd627e575bdc441d5ca9062')
    if revision>=831:
        patch=N/'ma5_factory829.patch'
        checked(patch,'fba9fb59e9d82159693b113d9d50ee778d7c62e14a07b2ad7cb7cf1d9dd17cec')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'b1e24cc6f6403f7343dcc8a3b0d2834c5fb1a385ef2bcfb68685af3ba0254854')
    if revision>=832:
        patch=N/'ma5_stop832.patch'
        checked(patch,'c2819dd4a6d33bbeef91860cba2e222f5752dda5bf39281345b989cf88719ff8')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'e1402555c22a5c1a494ea1f9ebb7041a8713dcfab31178807083c0010df074f3')
    if revision>=835:
        patch=N/'ma5_release835.patch'
        checked(patch,'46794f2af7247fe1f98a95877259e82889a88c03447739918b218c6ef50d00f1')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'e4be9b657bc186dd4cfee599512a6c465871093905c48a5e42af630f08ac2108')
    if revision>=844:
        for name,sha in [('ma5_bank837.patch','46b801a44d23d03f751e15b9d456b52a1af0dd88d63edb808998b62be2f5ea59'),
                         ('ma5_single842.patch','4fb815b44438d94c6323b2c4b445991a8e96523869a60d42fd6b4c3e90fdac6b')]:
            patch=N/name
            checked(patch,sha)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'676c32aa008b1116b69e98ee3038365734e47a999ffcb54582e07cc681e0ccbb')
        checked(d/'ma5_hps635.h','37c10c0463268f2c7660d790c956e1635f0283f3d162d81534e8532a73d273a1')
    if revision>=857:
        for name,sha in [
            ('ma5_atr843.patch','db43cdadff8b30f078db972fd2bb2f467248f4b2b001224eef9355bf96f1649a'),
            ('ma5_atsu845.patch','7d6379b8bf6a506db3fce142c754365dd4a5ad760733ed6a53bdf1c899f25efd'),
            ('ma5_timer848.patch','063bfe891f41e8e0f8cb3657fa593767a75261f90803db3c4c861cc7ed75dd89'),
            ('ma5_pad850.patch','4a90df53c23a34190125cf79bab6ea94b630b06fbd55d31e28c5be0db638c2a5'),
            ('ma5_random854.patch','4d4b6635aa329785e781f3a3650c8c4255bd53a694f49cb198cd25d2964f0b2c'),
        ]:
            patch=N/name
            checked(patch,sha)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=861:
        patch=N/'ma5_missing861.patch'
        checked(patch,'7191471115d04f754d079f64b9bfaa508e3302fed60c6d3d6b66eee884c221e6')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_hps635.h','9b24fef6b74f3c89b9d2889408e281dd9f264a2e018f5260881abcfcd34f68f3')
        checked(d/'ma5_multi668.h','30b9912f44d80e4676a780df3fe931a2c758c5bae9cd6bb59edc106281bad66a')
    if revision>=870:
        for name,sha in (
            ('ma5_wt868.patch','51432de2683c8f09cb2df16d9a0ca1b3e93d872008d236a1c65e68312fbef023'),
            ('ma5_tracking870.patch','fd0a454206710045e4daac7603ec947b466e7f724200acd76b391e180778a762'),
        ):
            patch=N/name
            checked(patch,sha)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'9702d7020922d29de7fe0bd245fa0f3a5640c4cf7052a1c8d9fc588dae29545d')
    if revision>=871:
        patch=N/'ma5_tracks869.patch'
        checked(patch,'4fcc31a0947ec85139985ebde7a049c17ce283f6aef4b33d2ae827c0f60c716a')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_hps635.h','037d20897a886487588f17e85de58a0e74ec04bc8bffef815f9e201766bfd59e')
        checked(d/'ma5_multi668.h','b0bbf0eb5f94c62481c41c198173e9484e7a48712fffc69b91731a242ec85c40')
    if revision>=875:
        for name,sha in (
            ('ma5_schedule.c','65dcf9fd3738b4a4028a60b71b5306b2110430919ee95f9c653fa208e3038072'),
            ('ma5_fifo.c','c3470d94e8231f31287c7b105159a635870bdf08dab90c58920eeb6339e9094d'),
        ):
            (d/name).write_bytes((N/name).read_bytes().replace(b'\r\n',b'\n'))
            checked(d/name,sha)
        patch=N/'ma5_dual875.patch'
        checked(patch,'975d41a22195cfcfb3e2c66ec4f2449a56684bf4ec3c9ba9d1f8654189d55c48')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_schedule.c','a8d042e8d7edb577a8e13cf5da2dc0b9e46b0e0a8a4bb7df2756b5e2040edab5')
        checked(d/'ma5_fifo.c','1342ec384315e5cbf72d0d3614abb796e5ad985c168d59b52df7872c54cf9245')
    if revision>=878:
        patch=N/'ma5_levels873.patch'
        checked(patch,'d61a20320273047f91b8c7a8feb511a6d433d399021d30b63d75414ba6d1393c')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','0cdcab93b7eab6bce6123ba1866c05002f35aac22717be942fadee8dec08d8a5')
    if revision>=879:
        patch=N/'ma5_mobile876.patch'
        checked(patch,'45f7f273632a35960903792afc0e94c6d6d18b7637bc32909a840782b2c522d6')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'c182651f94bf200f56a3b33491e7ea381c969326b632393c5d91e38a8d0478ca')
        checked(d/'ma5_schedule.c','9867710fe3c38b8a2fcbc04512cee120970709fbbbf05fdcd0afbd0354321ce2')
    if revision>=881:
        patch=N/'ma5_atr881.patch'
        checked(patch,'0227a280f92444549c462e8b49e05e4061a522e2db8257d76bc71638e1dc44c9')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'c79eacdb593c3735fa9616b3a34f4409e0f0354cb94ad7b935f974d115a144b6')
    if revision>=883:
        patch=N/'ma5_gain882.patch'
        checked(patch,'6e9ea312debb39658f7b21ef241c8465eecf3d41d992d2c919678e264c4b8942')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_multi668.h','36ffea3683295e45dd9fc4ff96a7a48c3ba011e0b985327def09c7886778ecf6')
    if revision>=891:
        patch=N/'ma5_choke891.patch'
        checked(patch,'cb9661306ea216fc82fa21d8fa85a28e081f9a15f2275e17e12a93bf451b53aa')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'36b92815102f5671a8c8753249b9d3561241fd190ee3979d92ab7c3f14afe1ee')
    if revision>=893:
        for name,sha in (
            ('ma5_cue888.patch','2101cb4a26d64a05c1ef87e2a10f88e6a260d75372d604c843daf34464f0b80b'),
            ('ma5_directory890.patch','801e5377050bd3c9b250894463e0be14dd14d831c4030a697804d27084d62c75'),
            ('ma5_kit893.patch','a2fd480530a3addf56f8cc896884b560a871f170fd6ec84312f4f9338d0a787e'),
        ):
            patch=N/name
            checked(patch,sha)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'d5b7a845f8dc291b166175350ea37f2ff89fa6becba7fafd8511513f6f5e7c6e')
        checked(d/'ma5_hps635.h','e47ca87eec671cf162232b298ba630401210aaaedc034b9fb2b5a2d40f61ae53')
        checked(d/'ma5_multi668.h','52fa8705ad3bf4036cc206d66400b5c630358ca48c4dd937591f6ea56e68ae08')
        checked(d/'ma5_atr.c','5bfeeedcfca87fc6b85cbedbf37c0f2b9f9625e131e95ee123d48ac95b33d018')
    if revision>=894:
        score=d/'ma_score.c'
        score.write_bytes((N/'ma_score.c').read_bytes().replace(b'\r\n',b'\n'))
        checked(score,'e0260e384732ee9361e839b84b1cda6f54bf252677c2f8dae8aa6fe42069c73c')
        patch=N/'ma5_pressure890b.patch'
        checked(patch,'499ee26e6b4b4be68cd1cec265013dcf14c07bddf4c966ce772fb5fc7680fd0c')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(score,'186a101533adc7615b433da639503a594d8530a201da2328ae6931d2ec7d953a')
        checked(path,'fc2e718636ffac62cdf5f74443c3146ee2514c00157f08ff13386a700fd1640b')
        checked(d/'ma5_schedule.c','ae06a3b2b60dc80bac331a48468089e5a73ad6b4b3f4c0de8ab15b2822926ecb')
    if revision>=897:
        patch=N/'ma5_kit897.patch'
        checked(patch,'f13dbcc6d77d88014742cb0b0da7d4b9b4406a1695a7667a8f22329ad0560150')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'cd41fb6797722226f2f5e0589f1276970c80d48d338c3ba231d3e24d10d840e1')
    if revision>=907:
        for name,pin,result in (
            ('ma5_rekey901.patch','5a9ddd58fe4e17786a6a1e37417cbe475fa0da9c36e43bb4bb063e3c9be50976',
             '17a365a65c1101887b0f842f7afe13210f6d160140c0a4089dd6a02b49334ee5'),
            ('ma5_al902.patch','d3dffc19dec5ad79e16e4b90bb5730a3dd42b9131d0e9558aacf8c4f52fccd8d',
             '29b9aa799d9741896db1254a2e05d19d00b945c7e00319bbe6b0ea860b73c02d')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
            checked(path,result)
    if revision>=918:
        for name,pin,result in (
            ('ma5_fifo912.patch','13ff8e6753461bdbb8c8f1965cf45687c45e8dba7cf20e5d64e2168955122b55',
             '60d3dfc2708ca6d8fa8b6f390ded5cbc002cf11afd3183838f6c88dedb873327'),
            ('ma5_pages913.patch','90955ef798ecc40bb182229a02e7a8ef03dc962a8f24c3b436cf6c508afb2b21',
             '456fd951e7ae407bfba0750679691e4ec21404d218f8d9ab8804adc7655b0b3e')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
            checked(path,result)
        checked(d/'ma5_schedule.c','f622ccf55957e709be8c4480b815517d919f93125618f28321d6a8edd889070d')
    if revision>=921:
        patch=N/'ma5_mspi921.patch'
        checked(patch,'81003174a17d2ce4476231a923894057ccfd5e28b3ea474e7641b48f51d4291d')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'2ee99235b28320bffba5eeaf8e78df5ec8f1b5a2bd17115aad2c6b4b148266d3')
        checked(d/'ma5_mspi.c','196c8afe67262ef3095abd013c3343a88a6e0be2d477c2b5a2b3d97042fd51e0')
    if revision>=922:
        patch=N/'ma5_pro920.patch'
        checked(patch,'45261e601535a4c584efb341af82b59ca62ce7cb563fc1255a8d26ca90834247')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(path,'e4e97b02fd9e20ccb853397872284ca16b0aae6524516b804a1d97db25915658')
        checked(d/'ma5_schedule.c','b57a7d9fb49db7ef2e71654b907edb5339a8f166e38506d3d5cc159c0c8e3a2e')
    if revision>=933:
        for name,pin in (
            ('ma5_pro925.patch','48741c50410078b2fb3a8e63e4f205c43dc2ab89b97ee0b024b48d09225cd341'),
            ('ma5_cue926.patch','7ea40264fc035232d27886b11bd42a02bc00fc8b97d65809c8440a1e002fef36')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        checked(d/'ma5_schedule.c','1ec989d5577a2e4e8e823c071f605a50a99dc193bf574967f58ee2d5378f2761')
    if revision>=936:
        patch=N/'ma5_mobile932.patch'
        checked(patch,'be6166471ad414db863cfec8f9cf781349e061cae4ced855ebde0d6ce3730c94')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=937:
        for name,pin in (
            ('ma5_latch937.patch','c2b4de51ab1aee22e7178bc0c95a1c97afe3d2bc6db9f23f6f914e1a94743dc0'),
            ('ma5_mode934.patch','3c1af9177961b75a864665ff7230f2f926e52485351426f216450fd7f7f16d4f')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=941:
        for name,pin in (
            ('ma5_pair940.patch','503ff9d2e117b99fcece17e4545bb1520ecf9786847e7ea6d7d0aaf59c267b30'),
            ('ma5_wave941.patch','ffe1ee2c4bbb0de026a66f817190154b3ebb2648d6a14917ded340ba1025c086')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=951:
        patch=N/'ma5_stream951.patch'
        checked(patch,'74ae3b8e3dda44e3d6c3ef66ff2fec24b3b93a80fdcaefa35ab156e780271f6d')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=953:
        for name,pin in (
            ('ma5_fifo946.patch', '6ca44b3309d9f32e63cb36fb4b07279fd749bd44426a9c84d242ba387568e791'),
            ('ma5_mobile948.patch', '4adb8769f36f4057eaaa5b09148c081005fa0ce342431b9336348c8f827012d9')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=955:
        patch=N/'ma5_stereo955.patch'
        checked(patch,'8af280f68a6a3e1cf8cc47a5be5f35ea3641d814661b0a3e71678545bc395977')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=965:
        for name,pin in (
            ('ma5_stereo959.patch', 'fb5def734afd5066c1430e41311ab9d4c3d5cb1f053fb820009252d948b9c70b'),
            ('ma5_filter960.patch', 'd4efca6dcf84ab1f5715f579744e9ebbd7134830e9dc34cf22b0f787832be4f0'),
            ('ma5_sustain961.patch', 'e89bd5a5132fddce829c0ccd9d5584e71384f3baf8b3794e67d7bc87dd6bf17c'),
            ('ma5_pro962.patch', 'b55afabd558cb5a266d59e77b0ad760d7ec06cd64593bfeda0b418fe510b1cc9')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=979:
        for name,pin in (
            ('ma5_mobile971.patch', 'e4d2743650fa6245809529b357655d89a066cdbd9955ccd6e4586130b3add832'),
            ('ma5_pages975.patch', '56751728bf5a1201fa740f505a634eb3d5f739cfd752cc2e9a49a6bc69ffa53a'),
            ('ma5_stop977.patch', '97b581b8aa9d69c4f1f2875dd726def981445b97006ba989e8951e56c7fd44cb')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=982:
        for name,pin in (
            ('ma5_drum970.patch', 'b4f7fd7f72b464010150f7c823a4fd31333a14c36687beebe85286210442559f'),
            ('ma5_mobile972.patch', 'aad342baf0dac2c8924add1e5617eead79f4cd389b25244a56c8bc4b69d1e4d1'),
            ('ma5_tail978.patch', '97aca94c8bdef66fb0e323a90cec5db525c1cc1d3ebf575b85563499ef4aa4cc')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=993:
        for name,pin in (
            ('ma5_refill986.patch','3c091cf0a6eed9aab9f82253112e5a4e873812a4ac4a2ae97b4f1a25024a5944'),
            ('ma5_codec987.patch','f9f8600e0ffefae49700d4461fd4d2e63bd1664412fcff2434fcbb9d20422523'),
            ('ma5_hold989.patch','0f0978544dd446ed3e1a18882ed107c1d717fb2b52d9aa3cf76dbbff7294333d'),
            ('ma5_pcm992.patch','d2da6b47635c3f571764d16223dc82f78e09d6a61c6c4ae3699543851ccea51c')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=1016:
        for name,pin in (
            ('ma5_cc123_1006.patch','cf6f7b33bcd1dd55f2f81314c9a7daa7c5b0dbbd4ba9709f49011a9ce3674d0b'),
            ('ma5_master1007.patch','c20ccaf7932201e76ce853a5bc5dfbb2eaa5653aae6745e31df6d647e6509b7f'),
            ('ma5_latch1008.patch','414052de6153e7ec9bbf45ff750b0121d005b7d9ca3558555ae3ae1aa30fc2ae'),
            ('ma5_wt1010.patch','f3d13ee98067db8238ddc7356bf962fd165ad329134b499169f99684bb3c6fdc')):
            patch=N/name
            checked(patch,pin)
            subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
    if revision>=1021:
        patch=N/'ma5_triangle1007.patch'
        checked(patch,'0b02e210f357ccd515fca08c4c716c51b3621db0b4a0443503a3e560b0557aa3')
        subprocess.run(['git','-c','core.autocrlf=false','apply',patch],cwd=d,check=True)
        patch=N/'ma5_legato1017.patch'
        checked(patch,'b5277107b7e625b84f9025085278762f41e8e9d373eb553b2c31e5332022872f')
        # Triangle exclusion generalized the hat field on write_op.
        data=patch.read_bytes()
        if data.count(b'kind, wave, hat')!=2:raise ValueError('Check write_op declaration')
        subprocess.run(['git','-c','core.autocrlf=false','apply','-'],cwd=d,check=True,
                       input=data.replace(b'kind, wave, hat',b'kind, wave, group'))
    text=path.read_text(encoding='utf8')
    for t in [text,hps]:
        data=t.split('velocity_map[128] = {',1)[1].split('};',1)[0]
        v=bytes(map(int,re.findall(r'\d+',data)))
        if digest(v)!=LUT:raise ValueError('Check Mobile velocity table')
    return path
def compile_player(d,dll=False):
    flags=['-std=c11','-O3','-Wall','-Wextra','-Werror','-pedantic','-I.', '-I',N]
    if os.name=='nt':flags+=['-Wl,--no-insert-timestamp']
    if dll:flags+=['-shared','-Wl,--image-base,0x2e5700000']
    name='audit623.dll' if dll else CLI.name
    atr='ma5_atr.c' if (d/'ma5_atr.c').exists() else N/'ma5_atr.c'
    extra=[atr] if 'int ma5_atr_score(' in (d/'ma57render.c').read_text('utf8') else []
    if (d/'ma5_schedule.c').is_file():
        extra.extend(['ma5_schedule.c','ma5_fifo.c'])
    # Only the versioned MA5 build links this private parser ahead of the archive.
    if (d/'ma_score.c').is_file():
        extra.append('ma_score.c')
    mspi=d/'ma5_mspi.c' if (d/'ma5_mspi.c').exists() else N/'ma5_mspi.c'
    subprocess.run(['gcc',*flags,'ma57render.c',N/'ma5_packed.c',mspi,*extra,
                    N/'libma2357.a','-lm','-o',name],cwd=d,check=True)
    return d/name
def build(dest=CLI,revision=623):
    with tempfile.TemporaryDirectory(prefix='ma5_build623_') as root:
        d=Path(root)
        stage(d,revision)
        raw=compile_player(d).read_bytes()
        if not dest.exists():
            with dest.open('xb') as f:f.write(raw)
            dest.chmod(0o755)
        if dest.read_bytes()!=raw:raise FileExistsError(dest)
        return digest(raw)
if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out',type=Path)
    ap.add_argument('--revision',type=int,choices=REVISIONS,default=623)
    args=ap.parse_args()
    print(build(args.out or REVISIONS[args.revision],args.revision))
