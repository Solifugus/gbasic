' A handler's header ending in a word that is not public: refused by the
' rule's own action (handler_word_is_public), which must free what it holds.
server s( port: 0 )
    get "/x"( req ) private
        return { body: "x" }
    end get
end server
