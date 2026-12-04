'use strict';
const assert=require('assert'),m=require('../web/money.js');
assert.equal(m.fmt(123456),'₹1,234.56');                 // default INR, Indian grouping
assert.equal(m.fmt(12345678),'₹1,23,456.78');
assert.equal(m.fmt(-500),'₹5.00');                         // sign is added by the caller
m.setPrefs({currency:'USD',locale:'en-US'});assert.equal(m.fmt(123456789),'$1,234,567.89');
m.setPrefs({currency:'EUR',locale:'de-DE'});assert.equal(m.fmt(123456).replace(/\s/g,' '),'1.234,56 €');
assert.equal(m.moneyToNumber(m.fmt(123456)),1234.56);
m.setPrefs({currency:'GBP',locale:'en-GB'});assert.equal(m.fmt(99),'£0.99');
m.setPrefs({currency:'USD',locale:'en-US'});assert.equal(m.moneyToNumber(m.fmt(123456789)),1234567.89);
m.setPrefs({currency:'INR',locale:'bad locale!'});assert.equal(m.fmt(100),'₹1.00'); // bad locale falls back
console.log('PASS: money formatting');
