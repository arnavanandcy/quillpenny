'use strict';
const fs=require('fs'),vm=require('vm'),assert=require('assert');
const source=fs.readFileSync(__dirname+'/../web/app.js','utf8');
function extract(name,next){const a=source.indexOf('function '+name+'(');const b=source.indexOf('function '+next+'(',a+1);assert(a>=0&&b>a);return source.slice(a,b)}
const code=extract('periodTransactions','periodStats')+extract('periodStats','overview');
const context={tx:[{id:2,date:'2026-11-06',description:'Manual',type:'expense',category:'Bills',amount_minor:800000},{id:1,date:'2026-11-20',description:'CSV',type:'expense',category:'Food',amount_minor:20000}],dashboardPeriod:'all',analytics:{expenses:820000,categories:[{category:'Bills',amount:800000},{category:'Food',amount:20000}],months:[{month:'2026-11',expenses:820000,income:0}]}};
vm.createContext(context);vm.runInContext(code,context);
assert.equal(vm.runInContext('periodTransactions().length',context),2);
assert.equal(vm.runInContext('periodStats().expenses',context),820000);
assert.equal(vm.runInContext('periodTransactions().slice().sort((a,b)=>b.id-a.id)[0].description',context),'Manual');
context.dashboardPeriod='six';
assert.equal(vm.runInContext('periodStats().expenses',context),820000);
assert.equal(vm.runInContext('periodStats().categories.find(x=>x.category==="Bills").amount',context),800000);
console.log('PASS: frontend period aggregation includes manual and CSV, newest-record ordering independent of transaction date');
