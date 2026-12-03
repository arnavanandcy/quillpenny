/* Offline, limited text-PDF extractor. Does not support OCR, encryption, or complex CID fonts. */
'use strict';
async function extractPdfText(buffer){
 const bytes=new Uint8Array(buffer),latin=new TextDecoder('latin1');
 const whole=latin.decode(bytes);if(!whole.startsWith('%PDF-'))throw Error('This file is not a valid PDF.');
 if(/\/Encrypt\s+\d+\s+\d+\s+R/.test(whole))throw Error('Encrypted PDF. Please export an unencrypted text statement.');
 function ascii85(src){let str=latin.decode(src).replace(/<~/g,'').replace(/~>/g,''),out=[],group=[];for(const ch of str){if(/\s/.test(ch))continue;if(ch==='z'&&group.length===0){out.push(0,0,0,0);continue}let code=ch.charCodeAt(0);if(code<33||code>117)continue;group.push(code-33);if(group.length===5){let value=0;for(const n of group)value=value*85+n;out.push((value>>>24)&255,(value>>>16)&255,(value>>>8)&255,value&255);group=[]}}if(group.length){let length=group.length;while(group.length<5)group.push(84);let value=0;for(const n of group)value=value*85+n;for(let j=0;j<length-1;j++)out.push((value>>>(24-8*j))&255)}return new Uint8Array(out)}
 const chunks=[];let re=/stream\r?\n/g,m;
 while((m=re.exec(whole))&&chunks.length<150){
  let from=m.index+m[0].length,end=whole.indexOf('endstream',from);if(end<0)break;
  let data=bytes.slice(from,end);while(data.length&&(data[data.length-1]===10||data[data.length-1]===13))data=data.slice(0,-1);
  let obj=whole.slice(Math.max(0,m.index-1200),m.index),decoded='';
  try{if(/\/ASCII85Decode/.test(obj))data=ascii85(data);if(/\/FlateDecode/.test(obj)){if(typeof DecompressionStream==='undefined')throw Error('Browser does not support PDF decompression.');let stream=new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate'));decoded=latin.decode(await new Response(stream).arrayBuffer())}
   else if(!/\/Filter/.test(obj))decoded=latin.decode(data);
  }catch(e){continue}
  if(decoded)chunks.push(decoded);re.lastIndex=end+9;
 }
 function literal(v){let out='';for(let i=0;i<v.length;i++){let c=v[i];if(c==='\\'&&i+1<v.length){c=v[++i];if(c==='n')c='\n';else if(c==='r')c='\r';else if(c==='t')c='\t';else if(/[0-7]/.test(c)){let oct=c;for(let j=0;j<2&&/[0-7]/.test(v[i+1]||'');j++)oct+=v[++i];c=String.fromCharCode(parseInt(oct,8))}}out+=c}return out}
 function parseTextOps(stream){let lines=[];for(const block of stream.matchAll(/BT([\s\S]*?)ET/g)){let t=block[1],text='';let tokens=/(\((?:\\.|[^\\)])*\)|<[0-9a-fA-F]+>|\[(?:[^\]]*)\]|T\*|Td|TD|Tj|TJ|'|")/g;let match,prev='';while((match=tokens.exec(t))){let op=match[0];if(op==='Tj'||op==='TJ'||op==="'"||op==='"'){if(prev.startsWith('('))text+=literal(prev.slice(1,-1));else if(prev.startsWith('[')){for(const x of prev.matchAll(/\((?:\\.|[^\\)])*\)/g))text+=literal(x[0].slice(1,-1));}if(op==="'")text+='\n'}else if(op==='Td'||op==='TD'||op==='T*'){text+='\n'}else prev=op;}if(text.trim())lines.push(text)}return lines.join('\n')}
 let result=chunks.map(parseTextOps).filter(Boolean).join('\n').replace(/\n{3,}/g,'\n\n');
 if(result.trim().length<25)throw Error('This PDF has no readable text in supported encodings. It may be scanned or use complex embedded fonts. OCR is not bundled.');
 return result;
}
if(typeof module!=='undefined')module.exports={extractPdfText};
