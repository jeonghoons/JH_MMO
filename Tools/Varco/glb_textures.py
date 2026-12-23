# 사용: glbtex.py <glb> <출력 접두> — GLB의 base/orm/normal PNG를 꺼낸다
import json,struct,sys
b=open(sys.argv[1],'rb').read(); n=struct.unpack_from('<I',b,12)[0]; j=json.loads(b[20:20+n]); o=28+n
m=j['materials'][0]; p=m['pbrMetallicRoughness']
for k,r in (('base',p['baseColorTexture']),('orm',p['metallicRoughnessTexture']),('normal',m.get('normalTexture'))):
    if r:
        v=j['bufferViews'][j['images'][j['textures'][r['index']]['source']]['bufferView']]
        s=o+v.get('byteOffset',0); open(f"{sys.argv[2]}_{k}.png",'wb').write(b[s:s+v['byteLength']]); print(k,v['byteLength'])
