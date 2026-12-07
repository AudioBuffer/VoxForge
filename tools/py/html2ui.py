#!/usr/bin/env python3
"""HTML -> ui.json 转换器

支持的写法（越简单越好）：
  <div id="topbar" class="panel" data-text="btn_play" data-action="play"
       style="left:0;top:0;width:1080px;height:96px;background:#1a1c20"></div>

  - id          控件标识（必填）
  - class       panel / button / label / slider / canvas
  - data-text   i18n key
  - data-action 点击动作
  - style       left/top/width/height/background/color 支持 px 与 %

根容器 <body data-width="1080" data-height="2301"> 定义画布尺寸。

用法: html2ui.py ui.html ui.json
"""
import json, re, sys
from html.parser import HTMLParser

class P(HTMLParser):
    def __init__(self):
        super().__init__()
        self.widgets=[]; self.w=1080; self.h=2301; self.stack=[]

    def handle_starttag(self, tag, attrs):
        a=dict(attrs)
        if tag=='body' or (tag=='html' and not self.stack):
            if 'data-width' in a: self.w=int(a['data-width'])
            if 'data-height' in a: self.h=int(a['data-height'])
            return
        if tag in ('div','button','canvas','span','label','input'):
            st=self._style(a.get('style',''))
            self.stack.append(st)
            if 'id' in a:
                rect=[st.get('left',0), st.get('top',0), st.get('width',0), st.get('height',0)]
                w={'id':a['id'],
                   'type':a.get('class','panel').split()[0] if a.get('class') else self._default_type(tag),
                   'rect':rect}
                if st.get('background'): w['color']=st['background']
                if a.get('data-text'): w['text']=a['data-text']
                if a.get('data-action'): w['action']=a['data-action']
                self.widgets.append(w)

    def handle_endtag(self, tag):
        if self.stack: self.stack.pop()

    @staticmethod
    def _default_type(tag):
        return {'button':'button','canvas':'canvas','span':'label','label':'label','input':'slider'}.get(tag,'panel')

    @staticmethod
    def _style(s):
        out={}
        for part in s.split(';'):
            if ':' not in part: continue
            k,v=part.split(':',1); k=k.strip().lower(); v=v.strip()
            if k in ('left','top','width','height'):
                m=re.match(r'([\d.]+)\s*(px|%)?', v)
                if m:
                    val=float(m.group(1))
                    out[k]=val if m.group(2)=='px' else val  # 百分比由调用方按画布换算
                out[k]=out[k]
            elif k in ('background','background-color'):
                out['background']=parse_color(v)
            elif k=='color':
                out['color']=parse_color(v)
        return out

def parse_color(v):
    v=v.strip()
    if v.startswith('#'):
        h=v[1:]
        if len(h)==3: h=''.join(c*2 for c in h)
        if len(h)>=6:
            r,g,b=(int(h[i:i+2],16)/255 for i in (0,2,4))
            a=int(h[6:8],16)/255 if len(h)>=8 else 1.0
            return [round(r,3),round(g,3),round(b,3),round(a,3)]
    m=re.match(r'rgba?\(([^)]+)\)', v)
    if m:
        parts=[p.strip() for p in m.group(1).split(',')]
        if len(parts)>=3:
            r,g,b=(float(x)/255 for x in parts[:3])
            a=float(parts[3]) if len(parts)>3 else 1.0
            return [round(r,3),round(g,3),round(b,3),round(a,3)]
    return [0.13,0.14,0.16,1.0]

def main():
    src,dst=sys.argv[1],sys.argv[2]
    html=open(src,encoding='utf-8').read()
    p=P(); p.feed(html)
    doc={'version':1,'size':[p.w,p.h],'widgets':p.widgets}
    json.dump(doc,open(dst,'w',encoding='utf-8'),ensure_ascii=False,indent=2)
    print(f'{dst}  {len(p.widgets)} 个控件  {p.w}x{p.h}')

if __name__=='__main__': main()
