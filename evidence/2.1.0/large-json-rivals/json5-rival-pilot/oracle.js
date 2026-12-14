const p=require('./reference/lib'), fs=require('fs');
const obj=p.parse(fs.readFileSync(process.argv[2],'utf8'));
for (const k of Object.keys(obj).sort()) {
 const v=obj[k]; let s;
 switch(typeof v) {
 case 'string':s='s'+v;break;
 case 'number':{const b=Buffer.alloc(8);b.writeDoubleBE(v);s='n'+b.toString('hex');break;}
 case 'boolean':s=v?'b1':'b0';break;
 default: if(v!==null)throw Error('not scalar');s='z';
 }
 process.stdout.write(Buffer.byteLength(k)+':'+k+Buffer.byteLength(s)+':'+s+'\n');
}
